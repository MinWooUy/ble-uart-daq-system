# Kế hoạch Giai đoạn 2 & Phân chia công việc song song (Nhóm 3 thành viên)

Mục tiêu Giai đoạn 2: Giữ nguyên toàn bộ luồng Giai đoạn 1 (`BLE Adv → ESP32 ↔ STM32 → PC Console`) và mở rộng thành hệ thống **Thu nhận đa cảm biến (NTC, LDR, DHT11) + Lưu cấu hình trên Flash nội STM32 + Giám sát & Hiệu chỉnh tham số 2 chiều qua MQTT Web Dashboard + Database SQLite/CSV**.

---

## 1. Quy tắc làm song song không xung đột (Git Workflow)

1. Đảm bảo mốc Giai đoạn 1 và 2 tài liệu hợp đồng (`docs/protocol_spec.md`, `docs/mqtt_api_spec.md`) đã được commit lên nhánh **`main`** (gắn tag `v1.0-mvp`).
2. Mỗi thành viên tạo **1 nhánh riêng** từ `main` và chỉ sửa trong phạm vi thư mục phụ trách:

| Thành viên | Nhánh Git | Thư mục phụ trách chính |
| :--- | :--- | :--- |
| **Thành viên 1** | `feat/stm32-sensor-flash` | `common/protocol/`, `tests/`, `firmware/stm32_mcu2/` |
| **Thành viên 2** | `feat/esp32-mqtt-gateway` | `firmware/esp32_mcu1/` |
| **Thành viên 3** | `feat/web-dashboard` | `web_dashboard/`, `pc_console/` |

> **Lưu ý khi TV1 hoàn thành mở rộng `common/protocol/`:** TV1 merge sớm phần `common/protocol/` (đã PASS unit test `python scripts/run_tb.py`) vào `main` trước để TV2 kéo về (`git rebase main` hoặc `git merge main`) dùng chung đúng bộ struct & hàm đóng gói mới.

---

## 2. Phân rã nhiệm vụ chi tiết cho từng thành viên

### Thành viên 1 — STM32F103C8T6: Cảm biến + Hiệu chuẩn + Flash nội + `common/protocol` v2
* **Công việc 1 — Mở rộng `common/protocol/` & Unit Test (ưu tiên làm đầu tiên):**
  * Thêm `PROTO_MSG_SENSOR_CONFIG = 0x04` vào `protocol.h`.
  * Định nghĩa 2 struct `proto_sensor_data_t` (13B) và `proto_sensor_config_t` (14B) + hàm `proto_pack_*` / `proto_unpack_*` (Little-Endian) đúng theo `docs/protocol_spec.md`.
  * Thêm test case vào `tests/common/tb_protocol.c` và chạy `python scripts/run_tb.py` PASS 100%.
* **Công việc 2 — Cấu hình `.ioc` & Viết `sensor_driver.h/.c`:**
  * Bật `ADC1` cho **`PA0` (NTC)** và **`PA1` (Quang trở LDR)**.
  * Bật `TIM2` (Prescaler `71` tại 72 MHz → 1 tick = `1 µs`) + **`PB0`** đọc **DHT11** (chu kỳ đọc ≥ 2000 ms).
  * Cài công thức hiệu chuẩn tuyến tính $y_{\text{cal}} = a \cdot y_{\text{raw}} + b$, bộ lọc làm mượt **EMA**:
    $$y_{\text{filt}}[n] = \frac{\alpha \cdot y_{\text{cal}}[n] + (100 - \alpha) \cdot y_{\text{filt}}[n-1]}{100}$$
    và kiểm tra ngưỡng cảnh báo nhiệt `temp_thresh_x100` (vượt ngưỡng thì nháy LED `PC13` nhanh).
* **Công việc 3 — Lưu/đọc cấu hình trên Flash nội (`flash_storage.h/.c`):**
  * Lưu struct `flash_config_record_t` gồm `{ uint32_t magic; proto_sensor_config_t cfg; uint8_t crc8; uint8_t pad[3]; }`.
  * **3 nguyên tắc sống còn bảo vệ Flash STM32F103 clone:**
    1. Chỉnh `STM32F103C8TX_FLASH.ld`: giảm `FLASH LENGTH` từ `64K` xuống **`62K`**, dành riêng vùng **`0x0800F800 .. 0x0800FFFF` (2 KB)** cho dữ liệu cấu hình *(vì chip clone `0x10010414` có thể có kích thước page Flash = **2 KB** thay vì 1 KB của ST chính hãng!)*.
    2. Chỉ ghi Flash khi nhận gói `PROTO_MSG_SENSOR_CONFIG` có `save_flash == 1` *(tuyệt đối **không** ghi định kỳ mỗi giây để tránh mòn tuổi thọ Flash ~10,000 chu kỳ xóa)*.
    3. Khi khởi động chip (`boot`), đọc Flash → kiểm tra `magic == 0xA55A1234` và `crc8` khớp mới nạp; nếu sai/trống thì dùng cấu hình mặc định.
* **Công việc 4 — Tích hợp `main.c`:**
  * Định kỳ mỗi `cfg.period_ms` (non-blocking bằng `HAL_GetTick()`): đọc cảm biến → đóng gói `PROTO_MSG_SENSOR_DATA` đẩy sang ESP32 qua `uart2_send_bytes()` và in tóm tắt ra PC Console `USART1`.
  * Khi nhận `PROTO_MSG_SENSOR_CONFIG` từ `uart2_read_byte()`: kiểm tra miền giá trị hợp lệ → cập nhật cấu hình → ghi Flash (nếu `save_flash == 1`) → trả `PROTO_MSG_ACK` về ESP32 & in log ra `USART1`.
* **Cách tự test độc lập:** Nối CH340 vào `USART1` kiểm tra đọc NTC/LDR/DHT11; thử rút nguồn cắm lại kiểm tra Flash giữ cấu hình; viết script test ngắn gửi khung `SENSOR_CONFIG` thử vào `USART2`.

---

### Thành viên 2 — ESP32-S Gateway: NimBLE + Wi-Fi + MQTT + UART2 Bridge
* **Công việc 1 — Chuẩn bị môi trường chạy song song BLE + Wi-Fi trên ESP32-S:**
  * Trong Arduino IDE: chọn `Tools → Partition Scheme → Huge APP (3MB No OTA/1MB SPIFFS)`.
  * Cài 3 thư viện qua Library Manager: **`NimBLE-Arduino`**, **`PubSubClient`**, **`ArduinoJson`**.
* **Công việc 2 — Chuyển BLE Scan sang `NimBLE-Arduino`:**
  * Giữ nguyên lọc tiền tố `"SV:"` (Active Scan), lấy thêm **`RSSI`** (`dev->getRSSI()`).
  * Khi quét thấy sinh viên: gửi `PROTO_MSG_STUDENT_DATA` sang STM32 (giữ Giai đoạn 1) **và** publish JSON lên `khtn/daq_giahuy/student`.
* **Công việc 3 — Kết nối Wi-Fi + MQTT 2 chiều (`docs/mqtt_api_spec.md`):**
  * Tự kết nối lại (auto-reconnect non-blocking) khi mất Wi-Fi hoặc mất kết nối MQTT Broker.
  * **Luồng UART2 → MQTT:** Đọc `Serial2` qua `proto_parser_feed()`:
    * Gặp `PROTO_MSG_SENSOR_DATA` → unpack struct → đóng JSON publish lên `khtn/daq_giahuy/sensor`.
    * Gặp `PROTO_MSG_ACK` / `PROTO_MSG_NACK` (tương ứng gói cấu hình vừa gửi) → publish JSON lên `khtn/daq_giahuy/config/ack`.
  * **Luồng MQTT → UART2:** Subscribe `khtn/daq_giahuy/config/set`:
    * Parse JSON bằng `ArduinoJson` → nhân `100` các tham số gain/offset/threshold → đóng gói `PROTO_MSG_SENSOR_CONFIG` gửi xuống `Serial2`.
    * Bổ sung **Timeout 300ms & Retry tối đa 3 lần** nếu chưa thấy STM32 trả `ACK`; quá 3 lần thì publish `status: "TIMEOUT"` lên `config/ack`.
* **Cách tự test độc lập:** Dùng phần mềm **MQTTX** trên PC gửi JSON vào `khtn/daq_giahuy/config/set`, kiểm tra log hex frame và `ACK/TIMEOUT` trên Serial Monitor `COM17`.

---

### Thành viên 3 — Web Dashboard (`web_dashboard/`) + Database Logger (`pc_console/`)
* **Công việc 1 — Web Dashboard (`web_dashboard/index.html`, `style.css`, `app.js`):**
  * Nhúng `mqtt.js` và `Chart.js` qua CDN — chạy trực tiếp trên trình duyệt **Safari iPhone, Chrome Android, Laptop** không cần cài App/XAMPP.
  * **Khu vực 1 — Thẻ hiển thị trực tiếp (Live Cards):** Nhiệt độ NTC (Raw & Calibrated), Ánh sáng LDR (%), Nhiệt độ & Độ ẩm DHT11, đèn trạng thái cảnh báo `ALARM`, trạng thái kết nối MQTT Broker.
  * **Khu vực 2 — Biểu đồ thời gian thực (Real-time Charts):** Đồ thị đường trượt (giữ 50 mẫu gần nhất) cho NTC, LDR và DHT11.
  * **Khu vực 3 — Form Hiệu chỉnh tham số cảm biến:** Các ô nhập `Sample Period (ms)`, `NTC Gain / Offset`, `LDR Gain / Offset`, `EMA Alpha (%)`, `Ngưỡng cảnh báo (°C)`, checkbox `Lưu vào Flash STM32`, nút **Áp dụng** → publish JSON lên `config/set` và hiển thị thông báo kết quả từ `config/ack`.
  * **Khu vực 4 — Bảng điểm danh BLE:** Hiển thị `MSSV | Họ tên | RSSI (dBm) | Thời gian cập nhật` từ topic `student` + nút xuất CSV nhanh.
* **Công việc 2 — Database Logger (`pc_console/mqtt_db_logger.py`):**
  * Script Python dùng `paho-mqtt` + `sqlite3` (có sẵn trong Python) subscribe `.../sensor` và `.../student`, tự động lưu vào file `daq_history.db` (SQLite) kèm lệnh xuất lịch sử ra `.csv`.
* **Công việc 3 — Script giả lập test độc lập (`pc_console/mock_esp32_pub.py`):**
  * Script Python ngắn bắn JSON mẫu lên `.../sensor` và `.../student` mỗi 1 giây, đồng thời lắng nghe `.../config/set` và tự trả `.../config/ack` để test mượt 100% giao diện Web & Database trước khi ghép phần cứng.

---

## 3. Lộ trình tích hợp (Integration Milestones)

1. **Mốc 1 (Ngày 1–2):** TV1 chốt & merge `common/protocol/` v2 (Unit Test PASS). TV2 test xong `NimBLE + Wi-Fi + MQTT` chạy song song không crash. TV3 chạy xong Web + Đồ thị + SQLite với `mock_esp32_pub.py`.
2. **Mốc 2 (Ngày 3–4):** Ghép **TV2 + TV3** (ESP32 kết nối thật với Web qua MQTT Broker). TV1 hoàn thành đọc 3 cảm biến + lưu/đọc Flash nội trên STM32 (test riêng qua `COM18`).
3. **Mốc 3 (Ngày 5):** Ghép **TV1 + TV2 + TV3** toàn hệ thống, test kịch bản demo bảo vệ:
   * Che quang trở / chạm tay NTC → đồ thị trên Web (iPhone + Laptop) nhảy tức thời.
   * Nhập `ntc_offset = +2.0`, `period_ms = 500`, tích `Save to Flash` trên Web → nhận `ACK` xanh → giá trị & tốc độ đồ thị đổi ngay.
   * **Rút điện STM32 cắm lại** → cấu hình mới vẫn giữ nguyên nhờ Flash nội!
   * Bật LightBlue trên iPhone → bảng điểm danh BLE vẫn hoạt động song song bình thường và PC Console `COM18` vẫn hiện đầy đủ log.
