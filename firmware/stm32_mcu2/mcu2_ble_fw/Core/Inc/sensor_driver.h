#ifndef SENSOR_DRIVER_H
#define SENSOR_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include "protocol.h"

void sensor_driver_init(void); // Gọi sau MX_ADC1_Init / MX_TIM2_Init

// Gọi mỗi vòng main loop (non-blocking, trừ ~5 ms khi đọc 40 bit DHT11).
// Trả true khi có mẫu mới theo cfg->period_ms, kết quả ghi vào *out.
bool sensor_task(const proto_sensor_config_t *cfg, proto_sensor_data_t *out);

#endif /* SENSOR_DRIVER_H */
