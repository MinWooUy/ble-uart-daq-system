# Firmware MCU2 — STM32F103C8T6 (STM32CubeIDE)

## Cách tạo project STM32CubeIDE tại thư mục này
1. Mở **STM32CubeIDE** → `File → New → STM32 Project`.
2. Chọn chip: **`STM32F103C8T6`**.
3. Chọn **Location**: trỏ vào thư mục `firmware/stm32_mcu2/` này (tắt *Use default location*).
4. Trong giao diện CubeMX (`.ioc`):
   - **SYS → Debug:** chọn `Serial Wire` (bắt buộc để nạp/debug qua ST-Link không bị khóa chip!).
   - **RCC → HSE:** chọn `Crystal/Ceramic Resonator` (nếu dùng thạch anh ngoài 8MHz trên Blue Pill → Clock 72MHz).
   - **USART1:** Mode `Asynchronous`, `115200 8N1` (PA9/PA10 → nối PC qua CH340).
   - **USART2:** Mode `Asynchronous`, `115200 8N1` (PA2/PA3 → nối ESP32). Bật **USART2 global interrupt** trong tab **NVIC**.
   - *(Khuyên dùng)* Trong tab **Project Manager → Advanced Settings**, chuyển driver của `USART2` sang **LL** (hoặc dùng thanh ghi `USART2->SR` / `USART2->DR` trong `USART2_IRQHandler`) để cài đặt **Ring Buffer + Ngắt RXNE/TXE** rõ ràng và hiệu năng cao.

## Nhiệm vụ của MCU2 (Giai đoạn 1)
1. **ISR `USART2_IRQHandler`:**
   - Khi có cờ `RXNE`: đọc 1 byte từ thanh ghi `DR` đẩy ngay vào `rx_ring_buffer`.
   - Khi bật ngắt `TXE` và có cờ `TXE`: lấy 1 byte từ `tx_ring_buffer` ghi vào `DR`; nếu buffer rỗng thì tắt ngắt `TXE`.
2. **`main()` loop:**
   - Rút từng byte từ `rx_ring_buffer` nạp vào **Protocol Parser**.
   - Khi giải mã thành công 1 frame `MSG_STUDENT_DATA`:
     - Gửi frame `MSG_ACK` vào `tx_ring_buffer` (bật ngắt `TXE` để trả về ESP32).
     - Format thông tin (`ID Student`, `Name`, `SEQ`) in ra `USART1` lên **PC Console**.
   - Khi gói lỗi CRC/khung: gửi `MSG_NACK` về ESP32 và ghi log lỗi lên PC Console.
