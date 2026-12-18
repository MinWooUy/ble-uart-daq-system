#ifndef FLASH_STORAGE_H
#define FLASH_STORAGE_H

#include <stdint.h>
#include <stdbool.h>
// Include tương đối để Arduino IDE (junction src/common) cũng tìm được, không cần thêm include path
#include "../protocol/protocol.h"

#ifdef __cplusplus
extern "C"{
#endif

#define FLASH_CFG_MAGIC 0xA55A1234UL

// Bản ghi cấu hình trên Flash: 20 byte = 10 halfword.
// cfg lưu dạng đã pack Little-Endian (proto_pack_sensor_config) nên không phụ thuộc padding struct.
// Thứ tự ghi: cfg + crc8 + pad trước, magic SAU CÙNG -> mất điện giữa chừng thì magic chưa có, load() bỏ qua.
typedef struct{
	uint32_t magic;
	uint8_t cfg[PROTO_SENSOR_CONFIG_LEN];
	uint8_t crc8; // crc8_compute trên cfg[]
	uint8_t pad;
}flash_config_record_t;

// Hàm truy cập Flash do nền tảng cung cấp (STM32: HAL_FLASH trong main.c, PC test: mảng RAM giả lập)
typedef struct{
	uint32_t addr;                                      // Địa chỉ đầu page dành cho cấu hình
	bool (*erase_page)(uint32_t addr);                  // Xóa page chứa addr về 0xFF
	bool (*program_u16)(uint32_t addr, uint16_t value); // Ghi 1 halfword (addr chẵn)
	void (*read)(uint32_t addr, uint8_t *dst, uint16_t len);
}flash_storage_if_t;

void flash_storage_init(const flash_storage_if_t *flash_if); // flash_if phải tồn tại suốt chương trình (static)
bool flash_storage_load(proto_sensor_config_t *cfg);         // false: Flash trống / magic sai / CRC sai
bool flash_storage_save(const proto_sensor_config_t *cfg);   // Bỏ qua xóa-ghi nếu nội dung đã giống hệt

#ifdef __cplusplus
}
#endif

#endif /* FLASH_STORAGE_H */
