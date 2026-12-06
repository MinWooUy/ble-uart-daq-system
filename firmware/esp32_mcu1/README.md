# Firmware MCU1 — ESP32 (Arduino IDE)

## Cấu trúc sketch
Arduino IDE yêu cầu file `.ino` phải **trùng tên với thư mục chứa nó**:
- `esp32_ble_gateway/esp32_ble_gateway.ino`

## Nhiệm vụ của MCU1 (Giai đoạn 1)
1. Khởi tạo `Serial` (UART0 — debug qua USB lên PC) và `Serial2` (UART2: `GPIO16` RX, `GPIO17` TX, `115200 8N1` — nối STM32).
2. Khởi tạo **BLE Scan** với **Active Scan = true** (`pBLEScan->setActiveScan(true)`).
3. Lọc các thiết bị có `Local Name` bắt đầu bằng `SV:` (ví dụ `SV:22120123:NguyenAn`), tách `ID Student` và `Name`.
4. Chống gửi trùng liên tục (ví dụ giới hạn tần suất gửi cùng 1 sinh viên trong khoảng 2–3 giây).
5. Đóng gói frame theo `docs/protocol_spec.md`, đẩy sang STM32 qua `Serial2`.
6. Đọc dữ liệu trả về từ `Serial2` để xử lý `ACK` / `NACK` từ STM32 (và in trạng thái ra `Serial` để dễ debug).
