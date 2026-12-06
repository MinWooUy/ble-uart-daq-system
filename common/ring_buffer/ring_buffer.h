#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdint.h>
#include <stdbool.h>

// Đặt thêm khối này để file.ino bên Arduino IDE biên dịch được bằng C++
// Có thẻ gọi hàng bằng C thuần không bị lỗi linker undefined reference

#ifdef __cplusplus 
extern "C"{
#endif

typedef struct
{
	uint8_t *buffer;
	uint16_t size;
	volatile uint16_t head;
	volatile uint16_t tail;
	volatile uint32_t overflow_count;
} ring_buffer_t;

void rb_init(ring_buffer_t *rb, uint8_t *buf, uint16_t size);
bool rb_is_empty(const ring_buffer_t *rb);
bool rb_is_full(const ring_buffer_t *rb);
bool rb_push(ring_buffer_t *rb, uint8_t data); // Đầy thì tăng overflow_count và trả false
bool rb_pop(ring_buffer_t *rb, uint8_t *data); // Rỗng thì trả false
uint16_t rb_available(const ring_buffer_t *rb);

#ifdef __cplusplus
}
#endif

#endif /*RING_BUFFER_H*/