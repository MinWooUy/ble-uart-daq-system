# Ứng dụng phía PC (`pc_console/`)

> **`win32_app/` — DAQ Viewer (C thuần + Win32 + GDI + SQLite):** đồ thị realtime nhiều kênh, tự nhận cảm biến qua frame tự mô tả `SENSOR_DESC`/`SENSOR_DATA_V2`, lịch sử, xuất CSV, cảnh báo. Xem `win32_app/README.md`.

## 1. Hướng triển khai chính (Giai đoạn 2 — Mức 2: App PC qua UART CH340)
* **`uart_pc_app.py`** *(đang phát triển)*: Ứng dụng Desktop GUI viết bằng Python (`tkinter` + `pyserial` + `sqlite3`) kết nối trực tiếp cổng `COM` của mạch USB-TTL CH340 (`115200 8N1`, chạy offline 100%):
  * Hiển thị Live Cards & đồ thị thời gian thực cho 3 cảm biến (`NTC`, `LDR`, `DHT11`) + cảnh báo 3 bit `alarm`.
  * Hiển thị bảng điểm danh BLE (`MSSV | Họ tên | RSSI | Thời gian`).
  * Form hiệu chỉnh tham số cảm biến gửi lệnh `GET` / `SET ...` / `RESET` xuống `USART1` của STM32 (kèm tùy chọn lưu Flash nội).
  * Tự động lưu lịch sử vào `daq_history.db` (SQLite) và xuất file `.csv`.

*(Xem đặc tả lệnh `USART1` tại `docs/phase2_team_plan.md`).*

---

## 2. Script tham khảo từ hướng MQTT trước đó (đang có sẵn trong thư mục)
Hai script bên dưới được giữ lại để tham khảo / tái sử dụng phần lưu SQLite (`daq_history.db`) và xuất CSV:

```bash
python -m venv .venv
.venv/Scripts/python -m pip install -r pc_console/requirements.txt
.venv/Scripts/python pc_console/mock_esp32_pub.py
.venv/Scripts/python pc_console/mqtt_db_logger.py listen
.venv/Scripts/python pc_console/mqtt_db_logger.py export sensor sensor.csv
.venv/Scripts/python pc_console/mqtt_db_logger.py export student students.csv
```
