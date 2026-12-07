# Thiết kế Vùng đệm vòng (Ring Buffer) & Cơ chế Ngắt UART (RXNE / TXE)

Tài liệu tổng hợp nguyên lý, mã giả và các điểm cần nắm vững cho phần **Vùng đệm vòng + Ngắt** (yêu cầu cốt lõi của môn *Thu nhận dữ liệu và giao tiếp máy tính*).

---

## 1. Kiến trúc Ring Buffer an toàn với Ngắt (Lock-free SPSC)

Hệ thống dùng mô hình **1 bên ghi – 1 bên đọc (Single Producer – Single Consumer)**:
* **`rx_rb` (Nhận UART):** Ngắt `RXNE` chỉ **ghi (`rb_push`)** → sửa `head`; vòng `main()` chỉ **đọc (`rb_pop`)** → sửa `tail`.
* **`tx_rb` (Truyền UART):** Vòng `main()` chỉ **ghi (`rb_push`)** → sửa `head`; ngắt `TXE` chỉ **đọc (`rb_pop`)** → sửa `tail`.

### Quy ước 4 điểm cốt lõi
1. **Cấp phát tĩnh (không dùng `malloc`):** Truyền mảng cố định (VD `uint8_t rx_buf[128]`) vào `rb_init`.
2. **Từ khóa `volatile` cho `head`, `tail`, `overflow_count`:** Ngăn trình biên dịch tối ưu hóa giữ giá trị cũ trong thanh ghi CPU khi hàm ngắt (ISR) thay đổi biến bất chợt.
3. **Phân biệt Rỗng và Đầy bằng cách chừa 1 ô trống** *(tránh dùng biến `count` chung gây race condition giữa ISR và `main()`)*:
   * **Rỗng:** `head == tail`
   * **Đầy:** `(head + 1) % size == tail` *(sức chứa tối đa = `size - 1` byte)*
4. **Thứ tự thao tác an toàn ngắt:**
   * Khi ghi (`rb_push`): **ghi dữ liệu vào `buffer[head]` TRƯỚC**, rồi mới cập nhật `head`.
   * Khi đọc (`rb_pop`): **đọc dữ liệu từ `buffer[tail]` TRƯỚC**, rồi mới cập nhật `tail`.

---

## 2. Mã giả 6 hàm của `common/ring_buffer/ring_buffer.c`

```text
FUNCTION rb_init(rb, buf, size):
    IF rb == NULL: RETURN
    rb.head ← 0; rb.tail ← 0; rb.overflow_count ← 0
    IF buf == NULL OR size < 2:
        rb.buffer ← NULL; rb.size ← 0
    ELSE:
        rb.buffer ← buf;  rb.size ← size

FUNCTION rb_is_empty(rb):
    IF rb == NULL OR rb.buffer == NULL OR rb.size < 2: RETURN true
    RETURN (rb.head == rb.tail)

FUNCTION rb_is_full(rb):
    IF rb == NULL OR rb.buffer == NULL OR rb.size < 2: RETURN true
    next_head ← (rb.head + 1) % rb.size
    RETURN (next_head == rb.tail)

FUNCTION rb_push(rb, data):
    IF rb == NULL OR rb.buffer == NULL OR rb.size < 2: RETURN false
    IF rb_is_full(rb):
        rb.overflow_count ← rb.overflow_count + 1
        RETURN false
    rb.buffer[rb.head] ← data                 // Ghi dữ liệu TRƯỚC
    rb.head ← (rb.head + 1) % rb.size         // Cập nhật head SAU
    RETURN true

FUNCTION rb_pop(rb, out_data):
    IF rb == NULL OR rb.buffer == NULL OR rb.size < 2 OR out_data == NULL: RETURN false
    IF rb_is_empty(rb): RETURN false
    *out_data ← rb.buffer[rb.tail]            // Đọc dữ liệu TRƯỚC
    rb.tail ← (rb.tail + 1) % rb.size         // Cập nhật tail SAU
    RETURN true

FUNCTION rb_available(rb):
    IF rb == NULL OR rb.buffer == NULL OR rb.size < 2: RETURN 0
    h ← rb.head; t ← rb.tail                  // Chụp 1 lần tránh lệch khi ISR xen ngang
    IF h >= t: RETURN (h - t)
    ELSE:      RETURN (rb.size - t) + h
```

---

## 3. Logic tích hợp Ngắt UART (`USART2` LL) trên STM32F103C8T6

### A. Hàm ngắt `USART2_IRQHandler()` (trong `stm32f1xx_it.c`)
Nguyên tắc vàng: **ISR phải cực ngắn, không gọi `printf`, không gọi `HAL_Delay`, không giải mã protocol trong ISR.**

```text
INTERRUPT USART2_IRQHandler():
    // 1. Ngắt NHẬN (RXNE: Receive Data Register Not Empty)
    IF LL_USART_IsActiveFlag_RXNE(USART2) AND LL_USART_IsEnabledIT_RXNE(USART2):
        byte ← LL_USART_ReceiveData8(USART2)  // Đọc thanh ghi DR (tự xóa cờ RXNE)
        rb_push(&usart2_rx_rb, byte)          // Đẩy nhanh vào RX Ring Buffer

    // 2. Xóa cờ lỗi Overrun (ORE) nếu có để không treo ngắt nhận
    IF LL_USART_IsActiveFlag_ORE(USART2):
        LL_USART_ClearFlag_ORE(USART2)

    // 3. Ngắt TRUYỀN (TXE: Transmit Data Register Empty)
    IF LL_USART_IsActiveFlag_TXE(USART2) AND LL_USART_IsEnabledIT_TXE(USART2):
        IF rb_pop(&usart2_tx_rb, &byte) == true:
            LL_USART_TransmitData8(USART2, byte)  // Gửi byte kế tiếp (tự xóa cờ TXE)
        ELSE:
            LL_USART_DisableIT_TXE(USART2)        // Hết dữ liệu -> PHẢI tắt ngắt TXE!
```

> **Lưu ý cực quan trọng về `TXE`:** Cờ `TXE` luôn bằng `1` mỗi khi thanh ghi truyền rỗng. Nếu hết dữ liệu trong `tx_rb` mà **quên tắt `LL_USART_DisableIT_TXE(USART2)`**, CPU sẽ bị kẹt vào ngắt `USART2_IRQHandler` liên tục vô hạn (treo toàn bộ `main()`!).

### B. Hàm gửi không chặn (`usart2_send_buffer`) gọi từ `main()`

```text
FUNCTION usart2_send_buffer(data, len):
    FOR i FROM 0 TO len - 1:
        rb_push(&usart2_tx_rb, data[i])
    LL_USART_EnableIT_TXE(USART2)             // Kích hoạt ngắt TXE để phần cứng tự đẩy từng byte
```

### C. Vòng lặp chính `while (1)` trên STM32F103C8T6

```text
STARTUP:
    rb_init(&usart2_rx_rb, rx_storage, 128)
    rb_init(&usart2_tx_rb, tx_storage, 128)
    proto_parser_init(&parser)
    LL_USART_EnableIT_RXNE(USART2)            // Bắt đầu lắng nghe dữ liệu từ ESP32

LOOP while (1):
    WHILE rb_pop(&usart2_rx_rb, &byte) == true:
        result ← proto_parser_feed(&parser, byte, &rx_frame)

        IF result == PROTO_PARSE_OK:
            IF rx_frame.type == PROTO_MSG_STUDENT_DATA:
                In thông tin sinh viên (SEQ, ID, Name) lên USART1 (PC Console)
                Đóng gói frame PROTO_MSG_ACK (payload = rx_frame.seq)
                Gửi frame ACK qua usart2_send_buffer(...) về ESP32

        ELSE IF result == PROTO_PARSE_ERR_CRC OR ERR_EOF OR ERR_LEN:
            In cảnh báo lỗi lên USART1 (PC Console)
            Đóng gói frame PROTO_MSG_NACK gửi về ESP32
```
