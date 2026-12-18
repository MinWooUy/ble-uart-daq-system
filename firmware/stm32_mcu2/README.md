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
  * `../../../common/storage`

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

## 4. Lưu cấu hình trên Flash nội (Giai đoạn 2)
* **Vùng nhớ:** `STM32F103C8TX_FLASH.ld` giảm `FLASH` còn `62K`; 2 KB cuối `0x0800F800..0x0800FFFF` (`CFG_FLASH_ADDR`) dành cho cấu hình.
* **Bản ghi 20 byte** (`flash_config_record_t`): `magic 0xA55A1234` + 14 byte cấu hình (pack Little-Endian) + `crc8` + `pad`. Ghi phần thân trước, `magic` sau cùng → mất điện giữa chừng thì bản ghi bị bỏ qua, dùng cấu hình mặc định.
* **Boot:** `cfg_load_at_boot()` in `[CFG] FLASH ...` (Flash hợp lệ) hoặc `[CFG] DEFAULT ...`.
* **Nhận `PROTO_MSG_SENSOR_CONFIG`:** kiểm tra miền giá trị → áp dụng → ghi Flash nếu `save_flash == 1` (bỏ qua nếu nội dung đã giống) → `ACK`. Sai miền: `NACK 0x04`; ghi Flash lỗi: `NACK 0x05`.

## 5. Đọc cảm biến (Giai đoạn 2)
* **`.ioc` (CubeMX 6.19):** `ADC1` `IN0` (`PA0`, NTC) + `IN1` (`PA1`, LDR), sampling `239.5 cycles`, clock ADC `/6` = 12 MHz; `TIM2` prescaler `71` (1 µs/tick); `PB0` = `DHT11` (Output Open Drain).
* **`Core/Src/sensor_driver.c`:** `sensor_task(&g_cfg, &data)` gọi mỗi vòng `while(1)`:
  * Mỗi `period_ms`: đọc ADC (trung bình 16 mẫu) → °C (phương trình Beta, `B = 3950`) / % → hiệu chuẩn `gain/offset` → lọc EMA `ema_alpha` → gửi `PROTO_MSG_SENSOR_DATA` sang ESP32 + in `[SENSOR] ...` lên PC Console.
  * DHT11 mỗi `max(period_ms, 2000)`: kéo `PB0` thấp 20 ms (non-blocking) rồi đọc 40 bit (~5 ms, không tắt ngắt).
* **Phần tính toán** nằm ở `common/sensor/sensor_calc.{h,c}` (unit test `python scripts/run_tb.py sensor_calc`).
* **LED `PC13`:** nháy 1000 ms; nháy nhanh 100 ms khi NTC vượt `temp_thresh_x100` (`alarm_flags` bit0).

## 6. Build & Nạp chip clone
* Bấm **`Ctrl + B`** trong STM32CubeIDE để tạo `Debug/mcu2_ble_fw.elf`.
* Nạp xuống board STM32F103 clone bằng OpenOCD CLI theo hướng dẫn tại `docs/stm32_clone_flashing_guide.md`.
