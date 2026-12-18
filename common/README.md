# Thư viện C thuần dùng chung (`common/`)

Chứa các module **C99 thuần** (không phụ thuộc HAL của STM32 hay thư viện Arduino) để dùng chung 100% giữa MCU1 (ESP32-S), MCU2 (STM32F103C8T6) và Unit Test trên PC:

* `ring_buffer/`: `ring_buffer.h`, `ring_buffer.c` — Vùng đệm vòng lock-free SPSC (an toàn cho ISR).
* `protocol/`: `crc8.h`, `crc8.c`, `protocol.h`, `protocol.c` — CRC-8 (`0x07`), đóng gói frame và State Machine 8 trạng thái.
* `storage/`: `flash_storage.h`, `flash_storage.c` — Lưu/đọc `proto_sensor_config_t` trên Flash. Không gọi HAL: nhận hàm xóa/ghi/đọc qua `flash_storage_if_t` (STM32 cài trong `main.c`, unit test dùng RAM giả lập).
* `sensor/`: `sensor_calc.h`, `sensor_calc.c` — Đổi ADC sang °C (NTC, phương trình Beta) / % (LDR), hiệu chuẩn `y = a·x + b`, lọc EMA, giải mã 5 byte DHT11, tính `alarm_flags`.

## Quy chuẩn & Cách nhúng vào 2 IDE

1. **Tương thích C (STM32) và C++ (Arduino ESP32):**
   Mọi file `.h` trong `common/` đều bọc 2 cặp riêng biệt:
   ```c
   #ifdef __cplusplus
   extern "C" {
   #endif
   /* Khai báo struct và prototype nằm ở giữa */
   #ifdef __cplusplus
   }
   #endif
   ```
2. **STM32CubeIDE:**
   * Tạo *Linked Folder* `common` trỏ tới thư mục này và thêm vào `Source Location`.
   * Trong `Properties → C/C++ General → Paths and Symbols → Includes → GNU C`, thêm 2 đường dẫn tương đối *(lưu ý Eclipse tự cộng thêm 1 cấp `../` khi build từ `Debug/`)*:
     * `../../../common/ring_buffer`
     * `../../../common/protocol`
     * `../../../common/storage`
     * `../../../common/sensor`
3. **Arduino IDE (ESP32):**
   * Tạo Directory Junction `src\common` bên trong thư mục sketch (`firmware/esp32_mcu1/esp32_ble_gateway/src/common`) trỏ về thư mục `common/` này để Arduino IDE tự biên dịch toàn bộ `.c` mà không phải copy trùng file.
