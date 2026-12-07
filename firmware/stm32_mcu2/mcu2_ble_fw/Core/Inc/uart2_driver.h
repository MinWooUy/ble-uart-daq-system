#ifndef UART2_DRIVER_H
#define UART2_DRIVER_H

#include <stdint.h>
#include <stdbool.h>

void uart2_driver_init(void);
void uart2_irq_handler(void);
bool uart2_read_byte(uint8_t *out_byte);
bool uart2_send_bytes(const uint8_t *data, uint16_t len);

#endif /* UART2_DRIVER_H */
