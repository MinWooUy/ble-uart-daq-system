#ifndef CRC8_H
#define CRC8_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"{
#endif

uint8_t crc8_compute(const uint8_t *data, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /*CRC8_H*/