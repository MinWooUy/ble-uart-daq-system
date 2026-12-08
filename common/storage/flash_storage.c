#include <stddef.h>
#include <string.h>
#include "flash_storage.h"
#include "../protocol/crc8.h"

static const flash_storage_if_t *s_if = NULL;

static void make_record(const proto_sensor_config_t *cfg, flash_config_record_t *rec){
	proto_sensor_config_t c = *cfg;
	c.save_flash = 0; // Cờ chỉ có nghĩa trong gói tin, không lưu -> 2 lần lưu cùng giá trị cho ra bản ghi giống hệt

	memset(rec, 0xFF, sizeof(*rec));
	proto_pack_sensor_config(&c, rec->cfg);
	rec->crc8 = crc8_compute(rec->cfg, PROTO_SENSOR_CONFIG_LEN);
	rec->magic = FLASH_CFG_MAGIC;
}

static bool program_bytes(uint32_t addr, const uint8_t *src, uint16_t len){
	for(uint16_t i = 0; i < len; i += 2){
		uint16_t hw = (uint16_t)((uint16_t)src[i] | ((uint16_t)src[i + 1] << 8));
		if(!s_if->program_u16(addr + i, hw)) return false;
	}
	return true;
}

void flash_storage_init(const flash_storage_if_t *flash_if){
	s_if = flash_if;
}

bool flash_storage_load(proto_sensor_config_t *cfg){
	if(s_if == NULL || cfg == NULL) return false;

	flash_config_record_t rec;
	s_if->read(s_if->addr, (uint8_t *)&rec, (uint16_t)sizeof(rec));

	if(rec.magic != FLASH_CFG_MAGIC) return false;
	if(rec.crc8 != crc8_compute(rec.cfg, PROTO_SENSOR_CONFIG_LEN)) return false;

	return proto_unpack_sensor_config(rec.cfg, PROTO_SENSOR_CONFIG_LEN, cfg);
}

bool flash_storage_save(const proto_sensor_config_t *cfg){
	if(s_if == NULL || cfg == NULL) return false;

	flash_config_record_t rec, cur;
	make_record(cfg, &rec);

	// Flash chỉ chịu ~10k chu kỳ xóa: nội dung đã giống thì không xóa-ghi lại
	s_if->read(s_if->addr, (uint8_t *)&cur, (uint16_t)sizeof(cur));
	if(memcmp(&cur, &rec, sizeof(rec)) == 0) return true;

	if(!s_if->erase_page(s_if->addr)) return false;

	const uint8_t *b = (const uint8_t *)&rec;
	const uint16_t body = (uint16_t)offsetof(flash_config_record_t, cfg);

	// Ghi phần thân trước, magic sau cùng (xem flash_storage.h)
	if(!program_bytes(s_if->addr + body, &b[body], (uint16_t)(sizeof(rec) - body))) return false;
	if(!program_bytes(s_if->addr, b, body)) return false;

	// Đọc lại xác nhận
	s_if->read(s_if->addr, (uint8_t *)&cur, (uint16_t)sizeof(cur));
	return memcmp(&cur, &rec, sizeof(rec)) == 0;
}
