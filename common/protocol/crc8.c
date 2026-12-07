#include <stddef.h>
#include "crc8.h"

#define POLYNOMIAL 0x07 // 0000 0111

uint8_t crc8_compute(const uint8_t *data, uint16_t len){
	if(data == NULL && len > 0) return 0;

	uint8_t crc = 0x00;

	for(uint16_t i = 0; i < len; i++){
		crc ^= data[i];

		for(uint8_t bit = 0; bit < 8; bit++){
			if((crc & 0x80U) != 0U){
				crc = (uint8_t)(crc << 1) ^ POLYNOMIAL;
			}else{
				crc = (uint8_t)(crc << 1);
			}
		}
	}

	return crc;
}