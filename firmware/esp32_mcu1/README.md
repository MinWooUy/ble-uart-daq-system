# Firmware MCU1 — ESP32-S (Arduino IDE)

## 1. Cấu trúc & Setup sau khi clone repo
Arduino IDE yêu cầu tên file `.ino` trùng tên thư mục chứa nó (`esp32_ble_gateway/esp32_ble_gateway.ino`) và chỉ tự biên dịch các file `.c/.h` đặt trong thư mục con `src/`.

Vì `src/` được liệt kê trong `.gitignore` để tránh trùng lặp với `common/`, khi clone repo về máy mới hãy tạo **Directory Junction** (Windows, chạy bằng user thường):

```powershell
cd <ROOT_PROJECT>\ble-uart-daq-system
cmd /c mkdir "firmware\esp32_mcu1\esp32_ble_gateway\src"
cmd /c mklink /J "firmware\esp32_mcu1\esp32_ble_gateway\src\common" "<ROOT_PROJECT>\ble-uart-daq-system\common"
```
*(Trên Linux/macOS dùng `mkdir -p firmware/esp32_mcu1/esp32_ble_gateway/src && ln -s ../../../../common firmware/esp32_mcu1/esp32_ble_gateway/src/common`).*

## 2. Cấu hình Arduino IDE & Thư viện
* **Thư viện cần cài:** `NimBLE-Arduino` (`v2.6.x` — nhẹ, chạy quét nền non-blocking).
* **Board:** `ESP32 Dev Module` *(để mở đầy đủ menu Partition Scheme; tương thích 100% chip ESP32-S / NodeMCU-32S)*.
* **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)` *(khuyên dùng)*.
* **Baud rate `Serial` & `Serial2`:** `115200 8N1`.
* **Chân UART2 nối STM32:** `GPIO16` (RX2 ← STM32 `PA2`), `GPIO17` (TX2 → STM32 `PA3`), chung `GND`.

## 3. Luồng hoạt động hiện tại (NimBLE + UART2 Protocol v2)
1. Bật **NimBLE Active Scan nền liên tục** (`pBLEScan->start(0, false)`, `setMaxResults(0)` không tích trữ RAM) để nhận `Local Name` trong gói *Scan Response* của iOS (app **LightBlue**).
2. Trong callback `MyScanCallbacks::onResult()` (Core 0): lọc tiền tố `"SV:"` với chu kỳ tối thiểu `SEND_INTERVAL_MS = 2000 ms`, lưu chuỗi payload và `RSSI` vào vùng đệm rồi bật cờ `ble_data_ready = true` (tránh gọi UART trực tiếp trong callback BLE).
3. Trong `loop()` (Core 1):
   * Khi `ble_data_ready == true`: đóng gói `PROTO_MSG_STUDENT_DATA` với payload `<MSSV>:<Name>:<RSSI>` (RSSI dBm ở cuối, tên quá dài thì cắt bớt để luôn giữ RSSI) bằng `proto_encode(...)`, gửi sang STM32 qua `Serial2.write(...)` và in log kèm `RSSI`.
   * Liên tục gọi `process_stm32_rx()` nạp byte từ `Serial2` vào `proto_parser_feed(...)` để giải mã `PROTO_MSG_ACK`, `PROTO_MSG_NACK` và `PROTO_MSG_SENSOR_DATA` từ STM32 (frame `0x05`/`0x07` dành cho App PC thì bỏ qua).

STM32 tách RSSI thành kênh 5 trong `SENSOR_DATA_V2`; App PC (`pc_console/win32_app`) vẽ RSSI theo thời gian và hiện bảng điểm danh.
