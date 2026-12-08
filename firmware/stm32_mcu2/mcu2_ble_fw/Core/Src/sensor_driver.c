/*
 * sensor_driver.c
 *
 * Đọc NTC (PA0 / ADC1_IN0), LDR (PA1 / ADC1_IN1), DHT11 (PB0 open-drain + TIM2 đếm 1 µs).
 * Phần tính toán (°C, %, hiệu chuẩn, EMA, giải mã DHT11, cảnh báo) nằm ở common/sensor/sensor_calc.
 */

#include "sensor_driver.h"
#include "sensor_calc.h"
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim2;

#define ADC_AVG_SAMPLES 16U
#define DHT11_MIN_PERIOD_MS 2000U  // DHT11 cần >= 1 s giữa 2 lần đọc, dùng 2 s cho chắc
#define DHT11_POWERUP_MS 1500U     // Chờ DHT11 ổn định sau khi cấp nguồn
#define DHT11_START_LOW_MS 20U     // Kéo DATA xuống thấp >= 18 ms để đánh thức
#define DHT11_BIT1_MIN_US 40U      // Mức cao ~27 µs = bit 0, ~70 µs = bit 1

typedef enum { DHT_IDLE, DHT_START_LOW } dht_state_t;

static dht_state_t dht_state = DHT_IDLE;
static uint32_t dht_tick = 0;      // IDLE: thời điểm được đọc lần tới; START_LOW: lúc bắt đầu kéo thấp
static bool dht_ok = false;
static int16_t dht_temp_x10 = 0;
static uint16_t dht_humi_x10 = 0;

static uint32_t last_sample_tick = 0;
static bool ntc_first = true, ldr_first = true;
static int16_t ntc_filt_x100 = 0;
static uint16_t ldr_filt_x10 = 0;

static uint16_t us_now(void){
	return (uint16_t)__HAL_TIM_GET_COUNTER(&htim2);
}

static uint16_t adc_read_avg(uint32_t channel){
	ADC_ChannelConfTypeDef ch = {0};
	ch.Channel = channel;
	ch.Rank = ADC_REGULAR_RANK_1;
	ch.SamplingTime = ADC_SAMPLETIME_239CYCLES_5;
	if(HAL_ADC_ConfigChannel(&hadc1, &ch) != HAL_OK) return 0;

	uint32_t sum = 0;
	for(uint32_t i = 0; i < ADC_AVG_SAMPLES; i++){
		HAL_ADC_Start(&hadc1);
		if(HAL_ADC_PollForConversion(&hadc1, 2) == HAL_OK){
			sum += HAL_ADC_GetValue(&hadc1);
		}
	}
	HAL_ADC_Stop(&hadc1);
	return (uint16_t)(sum / ADC_AVG_SAMPLES);
}

// Chờ chân DATA về mức level, quá timeout_us thì false. *elapsed_us = thời gian đã chờ.
static bool dht_wait(GPIO_PinState level, uint16_t timeout_us, uint16_t *elapsed_us){
	uint16_t t0 = us_now();
	while(HAL_GPIO_ReadPin(DHT11_GPIO_Port, DHT11_Pin) != level){
		if((uint16_t)(us_now() - t0) > timeout_us) return false;
	}
	if(elapsed_us != NULL) *elapsed_us = (uint16_t)(us_now() - t0);
	return true;
}

// Gọi khi đã kéo thấp đủ DHT11_START_LOW_MS. Block ~5 ms, KHÔNG tắt ngắt:
// ISR USART2 chỉ vài µs, nhỏ hơn nhiều so với khoảng cách 27/70 µs giữa bit 0 và 1.
static bool dht_read_frame(uint8_t b[5]){
	HAL_GPIO_WritePin(DHT11_GPIO_Port, DHT11_Pin, GPIO_PIN_SET); // Nhả bus, điện trở kéo lên đưa lên mức cao

	// Phản hồi: DHT11 kéo thấp ~80 µs rồi lên cao ~80 µs
	if(!dht_wait(GPIO_PIN_RESET, 100, NULL)) return false;
	if(!dht_wait(GPIO_PIN_SET, 100, NULL)) return false;
	if(!dht_wait(GPIO_PIN_RESET, 100, NULL)) return false;

	for(uint8_t i = 0; i < 40; i++){
		uint16_t high_us = 0;
		if(!dht_wait(GPIO_PIN_SET, 80, NULL)) return false;      // Mức thấp ~50 µs mở đầu mỗi bit
		if(!dht_wait(GPIO_PIN_RESET, 100, &high_us)) return false; // Đo độ rộng mức cao
		b[i / 8] = (uint8_t)(b[i / 8] << 1);
		if(high_us > DHT11_BIT1_MIN_US) b[i / 8] |= 1U;
	}
	return true;
}

static void dht_task(const proto_sensor_config_t *cfg){
	uint32_t now = HAL_GetTick();

	if(dht_state == DHT_IDLE){
		if((int32_t)(now - dht_tick) >= 0){
			HAL_GPIO_WritePin(DHT11_GPIO_Port, DHT11_Pin, GPIO_PIN_RESET);
			dht_state = DHT_START_LOW;
			dht_tick = now;
		}
		return;
	}

	if(now - dht_tick < DHT11_START_LOW_MS) return;

	uint8_t b[5] = {0};
	int16_t t = 0;
	uint16_t h = 0;
	dht_ok = dht_read_frame(b) && sensor_dht11_decode(b, &t, &h);
	if(dht_ok){
		dht_temp_x10 = t;
		dht_humi_x10 = h;
	}
	HAL_GPIO_WritePin(DHT11_GPIO_Port, DHT11_Pin, GPIO_PIN_SET);

	uint32_t period = (cfg->period_ms > DHT11_MIN_PERIOD_MS) ? cfg->period_ms : DHT11_MIN_PERIOD_MS;
	dht_tick = HAL_GetTick() + period;
	dht_state = DHT_IDLE;
}

void sensor_driver_init(void){
	HAL_ADCEx_Calibration_Start(&hadc1);
	HAL_TIM_Base_Start(&htim2);
	HAL_GPIO_WritePin(DHT11_GPIO_Port, DHT11_Pin, GPIO_PIN_SET);

	dht_tick = HAL_GetTick() + DHT11_POWERUP_MS;
	last_sample_tick = HAL_GetTick();
}

bool sensor_task(const proto_sensor_config_t *cfg, proto_sensor_data_t *out){
	if(cfg == NULL || out == NULL) return false;

	dht_task(cfg);

	if(HAL_GetTick() - last_sample_tick < cfg->period_ms) return false;
	last_sample_tick = HAL_GetTick();

	// NTC: °C -> hiệu chuẩn (offset_x100 cùng đơn vị °C×100) -> EMA. Hở/chập thì giữ giá trị lọc cũ.
	uint16_t ntc_raw = adc_read_avg(ADC_CHANNEL_0);
	int16_t ntc_c_x100 = 0;
	bool ntc_ok = sensor_ntc_adc_to_c_x100(ntc_raw, &ntc_c_x100);
	if(ntc_ok){
		int16_t cal = sensor_calibrate(ntc_c_x100, cfg->ntc_gain_x100, cfg->ntc_offset_x100, -4000, 12500);
		ntc_filt_x100 = sensor_ema(ntc_filt_x100, cal, cfg->ema_alpha, ntc_first);
		ntc_first = false;
	}

	// LDR: %×10 -> hiệu chuẩn (offset_x100 là %×100 nên chia 10) -> EMA
	uint16_t ldr_raw = adc_read_avg(ADC_CHANNEL_1);
	int16_t ldr_pct = (int16_t)sensor_ldr_adc_to_pct_x10(ldr_raw);
	int16_t ldr_cal = sensor_calibrate(ldr_pct, cfg->ldr_gain_x100, (int16_t)(cfg->ldr_offset_x100 / 10), 0, 1000);
	ldr_filt_x10 = (uint16_t)sensor_ema((int16_t)ldr_filt_x10, ldr_cal, cfg->ema_alpha, ldr_first);
	ldr_first = false;

	out->ntc_raw = ntc_raw;
	out->ntc_cal_x100 = ntc_filt_x100;
	out->ldr_raw = ldr_raw;
	out->ldr_pct_x10 = ldr_filt_x10;
	out->dht_temp_x10 = dht_temp_x10;
	out->dht_humi_x10 = dht_humi_x10;
	out->alarm_flags = sensor_alarm_flags(ntc_ok, ntc_filt_x100, cfg->temp_thresh_x100, dht_ok);
	return true;
}
