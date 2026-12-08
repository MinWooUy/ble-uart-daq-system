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

## 2. Cấu hình Arduino IDE
* **Board:** `NodeMCU-32S` *(hoặc `ESP32 Dev Module`)*
* **Baud rate Serial Monitor & `Serial2`:** `115200 8N1`
* **Chân UART2 nối STM32:** `GPIO16` (RX2 ← STM32 `PA2`), `GPIO17` (TX2 → STM32 `PA3`), chung `GND`.
* **Lưu ý tương thích Core 2.x / 3.x:** Dùng `String name = dev.getName().c_str();` và không gán giá trị trả về của `pBLEScan->start(1, false);`.

## 3. Luồng hoạt động thực tế (Giai đoạn 1 — Đã PASS)
1. Bật **BLE Active Scan** (`setActiveScan(true)`) để nhận `Local Name` trong gói *Scan Response* của iOS (app **LightBlue**).
2. Lọc thiết bị có tiền tố `"SV:"` (VD `SV:23207064:BuiGiaHuy`), bỏ `"SV:"` lấy payload `"23207064:BuiGiaHuy"`.
3. Chống gửi trùng liên tục bằng chu kỳ tối thiểu `SEND_INTERVAL_MS = 2000 ms`.
4. Đóng gói frame `PROTO_MSG_STUDENT_DATA` bằng `proto_encode(...)` và gửi sang STM32 qua `Serial2.write(...)`.
5. Đọc phản hồi từ `Serial2` qua `proto_parser_feed(...)` để in log `STM32 ACK` / `STM32 NACK`:
   ```text
   [ESP32 TX] SEQ=1 | DATA=23207064:BuiGiaHuy
   [ESP32 RX] STM32 ACK | ACK_SEQ=1
   ```
