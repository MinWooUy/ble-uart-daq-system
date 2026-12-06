#include <stddef.h>
#include "ring_buffer.h"

void rb_init(ring_buffer_t *rb, uint8_t *buf, uint16_t size){
	if(rb == NULL) return;

	rb->head = 0;
	rb->tail = 0;
	rb->overflow_count = 0;
	
	if(buf == NULL || size < 2){
		rb->buffer = NULL;
		rb->size = 0;
		return;
	}else{
		rb->buffer = buf;
		rb->size = size;
	}
}

bool rb_is_empty(const ring_buffer_t *rb){
	if(rb == NULL || rb->buffer == NULL || rb->size < 2) return true;
	// head: vị trí sắp ghi byte mới
	// tail: vị trí sắp đọc byte tiếp theo
	return(rb->head == rb->tail); // Đã đọc byte cuối tới chỗ ghi -> Không còn byte nào chưa đọc
}

bool rb_is_full(const ring_buffer_t *rb){
	if(rb == NULL || rb->buffer == NULL || rb->size < 2) return true;

	uint16_t next_head = (uint16_t)((rb->head + 1U) % rb->size);
	return(next_head == rb->tail);
}

bool rb_push(ring_buffer_t *rb, uint8_t data){ // Đầy thì tăng overflow_count và trả false
	if(rb == NULL || rb->buffer == NULL || rb->size < 2) return false;

	if(rb_is_full(rb)){
		rb->overflow_count+=1;
		return false;
	}else{
		rb->buffer[rb->head] = data;
		rb->head = (uint16_t)((rb->head + 1U) % rb->size); // Vị trí ghi byte tiếp theo
		return true;
	}
}

bool rb_pop(ring_buffer_t *rb, uint8_t *data){ // Rỗng thì trả false
	if(rb == NULL || rb->buffer == NULL || rb->size < 2 || data == NULL) return false;

	if(rb_is_empty(rb)){
		return false;
	}else{
		*data = rb->buffer[rb->tail]; // Đọc ra
		rb->tail = (uint16_t)((rb->tail + 1U) % rb->size); // Vị trí đọc byte tiếp theo
		return true;
	}
}

// Còn bao nhiêu byte có sẵn
uint16_t rb_available(const ring_buffer_t *rb){
	if(rb == NULL || rb->buffer == NULL || rb->size < 2) return 0;

	uint16_t h = rb->head;
	uint16_t t = rb->tail;

	if(h >= t){
		return h - t;
	}else{
		return (rb->size - t) + h;
	}
}