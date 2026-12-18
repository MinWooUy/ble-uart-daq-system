#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include "sensor_calc.h"

/* NTC: ADC giữa thang ~ 25 °C; ADC tính sẵn cho 50 °C và 0 °C (B = 3950); hở/chập -> false */
static void test_ntc(void){
	int16_t t = 0;
	assert(sensor_ntc_adc_to_c_x100(2048, &t));
	assert(abs(t - 2500) <= 5);

	assert(sensor_ntc_adc_to_c_x100(1081, &t)); /* R = 3588 Ω */
	assert(abs(t - 5000) <= 20);

	assert(sensor_ntc_adc_to_c_x100(3156, &t)); /* R = 33621 Ω */
	assert(abs(t - 0) <= 20);

	/* ADC tăng -> R_ntc tăng -> nhiệt độ giảm */
	int16_t t_lo = 0, t_hi = 0;
	assert(sensor_ntc_adc_to_c_x100(3000, &t_lo) && sensor_ntc_adc_to_c_x100(1000, &t_hi));
	assert(t_lo < t_hi);

	assert(!sensor_ntc_adc_to_c_x100(0, &t));
	assert(!sensor_ntc_adc_to_c_x100(NTC_ADC_FAULT_LOW, &t));
	assert(!sensor_ntc_adc_to_c_x100(4095, &t));
	assert(!sensor_ntc_adc_to_c_x100(2048, NULL));
}

static void test_ldr(void){
	assert(sensor_ldr_adc_to_pct_x10(0) == 0);
	assert(sensor_ldr_adc_to_pct_x10(4095) == 1000);
	assert(sensor_ldr_adc_to_pct_x10(2048) == 500);
	assert(sensor_ldr_adc_to_pct_x10(5000) == 1000); /* kẹp */
}

static void test_calibrate(void){
	assert(sensor_calibrate(2500, 100, 0, -4000, 12500) == 2500);  /* gain 1.00, offset 0 */
	assert(sensor_calibrate(2500, 105, -50, -4000, 12500) == 2575);
	assert(sensor_calibrate(-1000, 100, 200, -4000, 12500) == -800);
	assert(sensor_calibrate(900, 150, 0, 0, 1000) == 1000);        /* kẹp trên */
	assert(sensor_calibrate(10, 100, -50, 0, 1000) == 0);          /* kẹp dưới */
}

static void test_ema(void){
	assert(sensor_ema(1000, 2000, 50, true) == 2000);   /* lần đầu */
	assert(sensor_ema(1000, 2000, 100, false) == 2000); /* alpha 100% = không lọc */
	assert(sensor_ema(1000, 2000, 50, false) == 1500);
	assert(sensor_ema(1000, 2000, 30, false) == 1300);
	assert(sensor_ema(-1000, 1000, 50, false) == 0);

	/* Hội tụ về giá trị đầu vào */
	int16_t y = 0;
	for(int i = 0; i < 100; i++) y = sensor_ema(y, 2500, 30, false);
	assert(abs(y - 2500) <= 3);
}

static void test_dht11(void){
	int16_t t = 0;
	uint16_t h = 0;
	uint8_t ok[5] = {55, 0, 27, 3, 85};
	assert(sensor_dht11_decode(ok, &t, &h));
	assert(t == 273 && h == 550);

	uint8_t bad[5] = {55, 0, 27, 3, 86};
	assert(!sensor_dht11_decode(bad, &t, &h));

	uint8_t neg[5] = {40, 0, 2, 0x85, (uint8_t)(40 + 2 + 0x85)};
	assert(sensor_dht11_decode(neg, &t, &h));
	assert(t == -25 && h == 400);

	assert(!sensor_dht11_decode(NULL, &t, &h));
}

static void test_alarm(void){
	assert(sensor_alarm_flags(true, 2500, 4000, true) == 0);
	assert(sensor_alarm_flags(true, 4001, 4000, true) == SENSOR_ALARM_NTC_HIGH);
	assert(sensor_alarm_flags(true, 2500, 4000, false) == SENSOR_ALARM_DHT_ERR);
	/* NTC lỗi: chỉ báo bit2, không báo nhầm vượt ngưỡng */
	assert(sensor_alarm_flags(false, 9999, 4000, true) == SENSOR_ALARM_NTC_FAULT);
	assert(sensor_alarm_flags(false, 0, 4000, false) == (SENSOR_ALARM_NTC_FAULT | SENSOR_ALARM_DHT_ERR));
}

int main(void){
	test_ntc();
	test_ldr();
	test_calibrate();
	test_ema();
	test_dht11();
	test_alarm();

	printf("tb_sensor_calc: ALL 6 TESTS PASS\n");
	return 0;
}
