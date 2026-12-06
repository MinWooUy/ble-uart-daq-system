#include <assert.h>
#include <stdio.h>
#include "ring_buffer.h"

int main(void){
	ring_buffer_t rb;
	uint8_t buf[8];
	uint8_t out = 0;

	// test init
	rb_init(NULL, buf, 8);
	rb_init(&rb, buf, 1);
	assert(rb.buffer == NULL && rb.size == 0);
	rb_init(&rb, buf, 8);
	assert(rb.buffer == buf && rb.size == 8 && rb.head == 0 && rb.tail == 0 && rb.overflow_count == 0);

	// test cờ báo rỗng	
	assert(rb_is_empty(NULL) == true);
	assert(rb_is_empty(&rb) == true);

	// test tham số lỗi
	assert(rb_push(NULL, 0xAA) == false);
	assert(rb_pop(&rb, NULL) == false);
	assert(rb_available(NULL) == 0);

	// test FIFO cơ bản
	rb_push(&rb, 0x11);
	rb_push(&rb, 0x22);
	rb_push(&rb, 0x33);
	assert(rb_available(&rb) == 3);
	assert(rb_pop(&rb, &out) == true && out == 0x11);
	assert(rb_pop(&rb, &out) == true && out == 0x22);
	assert(rb_pop(&rb, &out) == true && out == 0x33);
	assert(rb_is_empty(&rb) == true);

	// Test đầy & Overflow
	uint8_t small_buffer[4];
	rb_init(&rb, small_buffer, 4);
	rb_push(&rb, 0xAA);
	rb_push(&rb, 0xBB);
	rb_push(&rb, 0xCC);
	assert(rb_is_full(&rb) == true);
	assert(rb_push(&rb, 0xDD) == false);
	assert(rb_available(&rb) == 3);
	assert(rb_is_full(&rb) == true);
	assert(rb.overflow_count == 1);

	// Test quay vòng
	assert(rb_pop(&rb, &out) == true && out == 0xAA);
	assert(rb_pop(&rb, &out) == true && out == 0xBB);
	assert(rb_available(&rb) == 1);
	rb_push(&rb, 0xEE);
	rb_push(&rb, 0xFF);
	assert(rb_available(&rb) == 3);
	assert(rb_is_full(&rb) == true);
	assert(rb_pop(&rb, &out) == true && out == 0xCC);
	assert(rb_pop(&rb, &out) == true && out == 0xEE);
	assert(rb_pop(&rb, &out) == true && out == 0xFF);
	assert(rb_is_empty(&rb) == true);
	assert(rb_pop(&rb, &out) == false);

	printf("tb_ring_buffer: PASS\n");
	return 0;
}