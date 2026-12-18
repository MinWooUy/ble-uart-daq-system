#ifndef SENSOR_CALC_H
#define SENSOR_CALC_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C"{
#endif

// Phần tính toán thuần C99 cho 3 cảm biến (không phụ thuộc HAL) -> unit test được trên PC

#define SENSOR_ADC_MAX 4095U

// NTC 10k mắc phân áp: 3.3V ─ R_FIXED ─ PA0 ─ NTC ─ GND
#define NTC_R_FIXED_OHM 10000.0f
#define NTC_R0_OHM 10000.0f   // Điện trở NTC tại 25 °C
#define NTC_BETA 3950.0f      // Hệ số B thông dụng của NTC 10k; sai lệch thì bù bằng ntc_gain/ntc_offset
#define NTC_T0_K 298.15f
#define NTC_ADC_FAULT_LOW 20U     // ADC sát 0: NTC chập xuống GND
#define NTC_ADC_FAULT_HIGH 4075U  // ADC sát 4095: NTC hở mạch

// Bit trong alarm_flags của proto_sensor_data_t
#define SENSOR_ALARM_NTC_HIGH 0x01U  // NTC vượt temp_thresh_x100
#define SENSOR_ALARM_DHT_ERR 0x02U   // DHT11 không phản hồi / sai checksum
#define SENSOR_ALARM_NTC_FAULT 0x04U // NTC hở hoặc chập

bool sensor_ntc_adc_to_c_x100(uint16_t adc, int16_t *temp_c_x100); // false nếu hở/chập
uint16_t sensor_ldr_adc_to_pct_x10(uint16_t adc);                     // 0..1000 (sáng hơn -> lớn hơn)

// y = gain_x100 * x / 100 + offset (offset cùng đơn vị với x), kẹp trong [lo, hi]
int16_t sensor_calibrate(int16_t x, int16_t gain_x100, int16_t offset, int16_t lo, int16_t hi);

// EMA: y = (alpha * x + (100 - alpha) * prev) / 100, alpha 1..100 (%). first = true -> trả thẳng x
int16_t sensor_ema(int16_t prev, int16_t x, uint8_t alpha, bool first);

// 5 byte DHT11: [humi_int, humi_dec, temp_int, temp_dec, checksum]. false nếu sai checksum
bool sensor_dht11_decode(const uint8_t b[5], int16_t *temp_x10, uint16_t *humi_x10);

uint8_t sensor_alarm_flags(bool ntc_ok, int16_t ntc_c_x100, int16_t thresh_x100, bool dht_ok);

#ifdef __cplusplus
}
#endif

#endif /* SENSOR_CALC_H */
