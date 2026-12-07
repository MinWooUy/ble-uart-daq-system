/*
 * uart2_driver.c
 *
 *  Created on: Dec 7, 2026
 *      Author: Windows 10 Pro Nvme
 */

#include <stddef.h>
#include "uart2_driver.h"
#include "ring_buffer.h"
#include "main.h"

#define TX_STORAGE_LEN 128
#define RX_STORAGE_LEN 128

static uint8_t rx_storage[RX_STORAGE_LEN];
static uint8_t tx_storage[TX_STORAGE_LEN];
static ring_buffer_t rx_rb;
static ring_buffer_t tx_rb;

void uart2_driver_init(void){
	rb_init(&tx_rb, tx_storage, TX_STORAGE_LEN);
	rb_init(&rx_rb, rx_storage, RX_STORAGE_LEN);

	LL_USART_EnableIT_RXNE(USART2);
}

void uart2_irq_handler(void){
	// Ngắt nhận (RXNE): có byre mới đến thanh ghi DR
	if(LL_USART_IsActiveFlag_RXNE(USART2) && LL_USART_IsEnabledIT_RXNE(USART2)){
		uint8_t rx_byte = LL_USART_ReceiveData8(USART2); // Đọc DR tự xóa cờ RXNE
		rb_push(&rx_rb, rx_byte);
	}

	// Xóa lỗi tràn phần cứng (ORE) nếu có để tránh bị kẹt ngắt liên tục
	if(LL_USART_IsActiveFlag_ORE(USART2)){
		LL_USART_ClearFlag_ORE(USART2);
	}

	// Ngắt truyền (TXE): thanh ghi truyền DR đang rỗng, sẵn sàng nhận byte kế
	if(LL_USART_IsActiveFlag_TXE(USART2) && LL_USART_IsEnabledIT_TXE(USART2)){
		uint8_t tx_byte = 0;
		if(rb_pop(&tx_rb, &tx_byte)){
			LL_USART_TransmitData8(USART2, tx_byte); // Ghi DR tự xóa cờ TXNE
		}else{
			LL_USART_DisableIT_TXE(USART2); // Hết dữ liệu -> Phải tắt ngắt TXE
		}
	}
}

bool uart2_read_byte(uint8_t *out_byte){
	return rb_pop(&rx_rb, out_byte);
}

bool uart2_send_bytes(const uint8_t *data, uint16_t len){
	if(data == NULL || len == 0) return false;

	if((uint16_t)((TX_STORAGE_LEN - 1U) - rb_available(&tx_rb)) < len){
		return false;
	}

	for(uint16_t i = 0; i < len; i++){
		rb_push(&tx_rb, data[i]);
	}

	LL_USART_EnableIT_TXE(USART2);
	return true;
}

