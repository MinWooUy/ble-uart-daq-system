# Thư viện C thuần dùng chung (`common/`)

Chứa các module **C99 thuần** (không phụ thuộc HAL của STM32 hay thư viện Arduino) để dùng chung trên cả MCU1 (ESP32), MCU2 (STM32) và Unit Test trên PC:

- `ring_buffer/`: Vùng đệm vòng (`ring_buffer.h`, `ring_buffer.c`).
- `protocol/`: Đóng gói frame, giải mã State Machine, tính CRC-8 (`protocol.h`, `protocol.c`, `crc8.h`, `crc8.c`).

## Lưu ý khi dùng chung cho cả STM32 (C) và ESP32 (Arduino C++)

1. Trong mọi file `.h` ở thư mục này, nhớ bọc khối sau để trình biên dịch C++ của Arduino IDE hiểu đúng ký hiệu hàm C:
   ```c
   #ifdef __cplusplus
   extern "C" {
   #endif

   /* Khai báo struct và hàm tại đây */

   #ifdef __cplusplus
   }
   #endif
   ```
2. **Tích hợp vào STM32CubeIDE:**
   - Thêm *Linked Folder* trỏ tới `common/` trong Project Explorer và thêm đường dẫn `common/ring_buffer`, `common/protocol` vào `Project Properties → C/C++ General → Paths and Symbols → Includes`.
3. **Tích hợp vào Arduino IDE (ESP32):**
   - Arduino IDE không tự động biên dịch file `.c` nằm ngoài thư mục sketch. Khi dùng Arduino IDE, bạn có thể tạo một bản copy (hoặc symlink/junction trên Windows) của thư mục `common/` vào `firmware/esp32_mcu1/esp32_ble_gateway/src/common/`.
