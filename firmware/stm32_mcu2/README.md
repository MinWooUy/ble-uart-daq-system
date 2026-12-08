# Firmware MCU2 — STM32F103C8T6 (STM32CubeIDE)

Project STM32CubeIDE nằm tại: **`firmware/stm32_mcu2/mcu2_ble_fw/`**.

## 1. Cấu hình ngoại vi trong `.ioc`
* **SYS → Debug:** `Serial Wire` (`PA13`/`PA14` — bắt buộc để không khóa nạp ST-Link).
* **RCC → HSE:** `Crystal/Ceramic Resonator` (thạch anh 8 MHz → PLL **72 MHz**).
* **GPIO:** `PC13` = `GPIO_Output` (LED nhịp tim trên Blue Pill).
* **USART1 (HAL):** `Asynchronous`, `115200 8N1` (`PA9` TX, `PA10` RX → nối PC qua USB-TTL CH340).
* **USART2 (LL):** `Asynchronous`, `115200 8N1` (`PA2` TX, `PA3` RX → nối ESP32 `UART2`), bật **`USART2 global interrupt`** trong NVIC.

## 2. Tích hợp thư viện `common/`
* Linked Folder `common` trỏ tới `ble-uart-daq-system/common` (đã thêm vào *Source Location*).
* Include paths (`Paths and Symbols → Includes → GNU C`) dùng đường dẫn tương đối *(Eclipse tự cộng thêm 1 cấp `../` khi build từ `Debug/`)*:
  * `../../../common/ring_buffer`
  * `../../../common/protocol`

## 3. Kiến trúc mã nguồn (Giai đoạn 1 — Đã PASS)
* **`Core/Inc/uart2_driver.h` & `Core/Src/uart2_driver.c`:**
  * Quản lý tĩnh `rx_rb` (128B) và `tx_rb` (128B).
  * `uart2_irq_handler()` xử lý độc lập 3 cờ `RXNE` (đẩy vào `rx_rb`), `ORE` (xóa tràn phần cứng), `TXE` (lấy từ `tx_rb` gửi ra DR và **tắt ngắt `TXE`** khi rỗng).
  * Được gọi 1 dòng từ `USART2_IRQHandler()` trong `Core/Src/stm32f1xx_it.c`.
* **`Core/Src/main.c`:**
  * Vòng `while (1)` non-blocking (dùng `HAL_GetTick()`, không dùng `HAL_Delay`): rút byte từ `uart2_read_byte()` → nạp `proto_parser_feed()`.
  * Khi giải mã hợp lệ `PROTO_MSG_STUDENT_DATA`: in `[STUDENT] SEQ=... | DATA=...` lên `USART1` (PC Console) và gửi ngược `PROTO_MSG_ACK` vào `tx_rb` qua `uart2_send_bytes()`.
  * Khi phát hiện lỗi khung/CRC: in `[PARSE ERR] code=...` và gửi ngược `PROTO_MSG_NACK`.
  * Cờ `#define ENABLE_LOOPBACK_TEST`: đặt `1` khi muốn tự test nối tắt `PA2 ↔ PA3`; đặt `0` khi chạy thật với ESP32.

## 4. Build & Nạp chip clone
* Bấm **`Ctrl + B`** trong STM32CubeIDE để tạo `Debug/mcu2_ble_fw.elf`.
* Nạp xuống board STM32F103 clone bằng OpenOCD CLI theo hướng dẫn tại `docs/stm32_clone_flashing_guide.md`.
