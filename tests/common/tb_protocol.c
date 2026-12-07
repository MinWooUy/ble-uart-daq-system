#include <stdio.h>
#include <assert.h>
#include "crc8.h"

int main(void){
	uint8_t d0 = 0x81;
	uint8_t d[2] = {0x81, 0x8E};

	uint8_t crc = crc8_compute(&d0, 1);
	assert(crc == 0x8E);

	uint16_t len = sizeof(d)/sizeof(d[0]);
	crc = crc8_compute(d, len);
	assert(crc == 0x00);

	const uint8_t s[] = "123456789";
	assert(crc8_compute(s,9) == 0xF4);

	printf("tb_protocol: PASS\n");
	return 0;
}