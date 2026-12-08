#include <stddef.h>
#include <math.h>
#include "sensor_calc.h"

static int16_t clamp16(int32_t v, int16_t lo, int16_t hi){
	if(v < lo) return lo;
	if(v > hi) return hi;
	return (int16_t)v;
}

bool sensor_ntc_adc_to_c_x100(uint16_t adc, int16_t *temp_c_x100){
	if(temp_c_x100 == NULL) return false;
	if(adc <= NTC_ADC_FAULT_LOW || adc >= NTC_ADC_FAULT_HIGH) return false;

	// Phân áp: V = Vcc * R_ntc / (R_fixed + R_ntc) -> R_ntc = R_fixed * adc / (4095 - adc)
	float r_ntc = NTC_R_FIXED_OHM * (float)adc / (float)(SENSOR_ADC_MAX - adc);

	// Phương trình Beta: 1/T = 1/T0 + ln(R/R0) / B
	float inv_t = (1.0f / NTC_T0_K) + logf(r_ntc / NTC_R0_OHM) / NTC_BETA;
	float t_c = (1.0f / inv_t) - 273.15f;

	float x100 = t_c * 100.0f;
	*temp_c_x100 = clamp16((int32_t)(x100 >= 0.0f ? x100 + 0.5f : x100 - 0.5f), INT16_MIN, INT16_MAX);
	return true;
}

uint16_t sensor_ldr_adc_to_pct_x10(uint16_t adc){
	if(adc > SENSOR_ADC_MAX) adc = SENSOR_ADC_MAX;
	// 3.3V ─ LDR ─ PA1 ─ R_10k ─ GND: sáng -> R_LDR nhỏ -> điện áp PA1 lớn
	return (uint16_t)(((uint32_t)adc * 1000U + SENSOR_ADC_MAX / 2U) / SENSOR_ADC_MAX);
}

int16_t sensor_calibrate(int16_t x, int16_t gain_x100, int16_t offset, int16_t lo, int16_t hi){
	int32_t y = ((int32_t)x * gain_x100) / 100 + offset;
	return clamp16(y, lo, hi);
}

int16_t sensor_ema(int16_t prev, int16_t x, uint8_t alpha, bool first){
	if(first || alpha >= 100U) return x;
	if(alpha == 0U) return prev;
	int32_t y = ((int32_t)alpha * x + (int32_t)(100U - alpha) * prev) / 100;
	return (int16_t)y;
}

bool sensor_dht11_decode(const uint8_t b[5], int16_t *temp_x10, uint16_t *humi_x10){
	if(b == NULL || temp_x10 == NULL || humi_x10 == NULL) return false;
	if((uint8_t)(b[0] + b[1] + b[2] + b[3]) != b[4]) return false;

	*humi_x10 = (uint16_t)(b[0] * 10U + (b[1] % 10U));

	// Một số bản DHT11 mới dùng bit7 của byte thập phân nhiệt độ làm dấu âm
	int16_t t = (int16_t)(b[2] * 10 + ((b[3] & 0x7FU) % 10U));
	*temp_x10 = (b[3] & 0x80U) ? (int16_t)-t : t;
	return true;
}

uint8_t sensor_alarm_flags(bool ntc_ok, int16_t ntc_c_x100, int16_t thresh_x100, bool dht_ok){
	uint8_t flags = 0;
	if(!ntc_ok){
		flags |= SENSOR_ALARM_NTC_FAULT;
	}else if(ntc_c_x100 > thresh_x100){
		flags |= SENSOR_ALARM_NTC_HIGH;
	}
	if(!dht_ok) flags |= SENSOR_ALARM_DHT_ERR;
	return flags;
}
