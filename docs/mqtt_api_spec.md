# Đặc tả giao tiếp MQTT & JSON Schema (Hợp đồng API Giai đoạn 2)

Tài liệu này là **Hợp đồng giao tiếp cứng** giữa **Thành viên 2 (ESP32-S Gateway)** và **Thành viên 3 (Web Dashboard + Database Logger)**. Hai bên bám đúng tên Topic và cấu trúc JSON dưới đây để code và test song song độc lập.

---

## 1. Thông số kết nối MQTT Broker

Khuyên dùng public broker hỗ trợ song song TCP (cho ESP32) và WebSocket (cho trình duyệt Web — kể cả Safari iPhone):

| Tham số | Giá trị đề xuất (EMQX Public) | Dự phòng (HiveMQ Public) |
| :--- | :--- | :--- |
| **Host** | `broker.emqx.io` | `broker.hivemq.com` |
| **ESP32 (TCP)** | Port `1883` | Port `1883` |
| **Web (WS — local HTTP)** | `ws://broker.emqx.io:8083/mqtt` | `ws://broker.hivemq.com:8000/mqtt` |
| **Web (WSS — HTTPS)** | `wss://broker.emqx.io:8084/mqtt` | `wss://broker.hivemq.com:8884/mqtt` |
| **Topic Prefix của nhóm** | `khtn/daq_giahuy` | `khtn/daq_giahuy` |

> *(Lưu ý: Nếu chạy Web bằng cách mở thẳng file `index.html` trên máy hoặc Live Server HTTP, dùng `ws://...:8083/mqtt`. Nếu đưa Web lên GitHub Pages HTTPS, bắt buộc dùng `wss://...:8084/mqtt`).*

---

## 2. Bảng danh sách Topics

| Topic | Chiều truyền | QoS | Retain | Mục đích |
| :--- | :---: | :---: | :---: | :--- |
| `khtn/daq_giahuy/student` | ESP32 → Web & DB | 0 | `false` | Dữ liệu sinh viên quét từ BLE Advertising + RSSI |
| `khtn/daq_giahuy/sensor` | ESP32 → Web & DB | 0 | `false` | Dữ liệu 3 cảm biến (NTC, LDR, DHT11) từ STM32 |
| `khtn/daq_giahuy/config/set` | Web → ESP32 → STM32 | 1 | `false` | Gửi bộ tham số hiệu chỉnh cảm biến & cờ lưu Flash |
| `khtn/daq_giahuy/config/ack` | STM32 → ESP32 → Web | 1 | `false` | Xác nhận STM32 đã áp dụng / lưu Flash thành công |

---

## 3. Chi tiết JSON Schema từng Topic

### A. `khtn/daq_giahuy/student` (ESP32 → Web / DB)
```json
{
  "seq": 1,
  "id": "23207064",
  "name": "BuiGiaHuy",
  "rssi": -58
}
```
* `seq`: Số thứ tự gói BLE đã gửi sang STM32 (`0..255`).
* `id`, `name`: Tách từ chuỗi `SV:<id>:<name>`.
* `rssi`: Cường độ sóng BLE đo trên ESP32 (đơn vị `dBm`, số âm).

---

### B. `khtn/daq_giahuy/sensor` (STM32 → ESP32 → Web / DB)
```json
{
  "seq": 12,
  "ntc_raw": 2048,
  "ntc_cal": 29.45,
  "ldr_raw": 1520,
  "ldr_pct": 62.5,
  "dht_temp": 29.0,
  "dht_humi": 68.0,
  "alarm": 0,
  "period_ms": 1000
}
```
* `ntc_raw`, `ldr_raw`: Giá trị ADC 12-bit thô (`0..4095`) đọc từ `PA0`, `PA1`.
* `ntc_cal`: Nhiệt độ NTC sau hiệu chuẩn tuyến tính $y = a \cdot x + b$ và lọc EMA (°C, chia `100.0` từ `ntc_cal_x100`).
* `ldr_pct`: Mức ánh sáng sau hiệu chuẩn & lọc (`0.0..100.0%`, chia `10.0` từ `ldr_pct_x10`).
* `dht_temp`, `dht_humi`: Nhiệt độ (°C) và độ ẩm (%) từ DHT11 (chia `10.0`).
* `alarm`: Bitmask cảnh báo (`0` = bình thường, bit 0 = vượt ngưỡng nhiệt NTC, bit 1 = lỗi đọc DHT11, bit 2 = NTC hở mạch / chập).
* `period_ms`: Chu kỳ lấy mẫu hiện tại trên STM32 (ms).

---

### C. `khtn/daq_giahuy/config/set` (Web → ESP32 → STM32)
```json
{
  "req_id": 5,
  "period_ms": 500,
  "ntc_gain": 1.05,
  "ntc_offset": -0.50,
  "ldr_gain": 1.00,
  "ldr_offset": 0.00,
  "ema_alpha": 30,
  "temp_thresh": 35.00,
  "save_flash": true
}
```
* `req_id`: Mã số yêu cầu phía Web (`1..255`, để khớp với `config/ack`).
* `period_ms`: Chu kỳ lấy mẫu cảm biến (`200..10000` ms).
* `ntc_gain`, `ntc_offset`: Hệ số $a$ và độ lệch $b$ hiệu chuẩn NTC (ESP32 nhân `100` chuyển thành `int16_t` khi đóng khung UART).
* `ldr_gain`, `ldr_offset`: Hệ số $a$ và độ lệch $b$ hiệu chuẩn quang trở LDR (ESP32 nhân `100`).
* `ema_alpha`: Hệ số lọc nhiễu số EMA (`1..100`, đơn vị `%`; `100` = không lọc, `20` = lọc mượt mạnh).
* `temp_thresh`: Ngưỡng nhiệt độ cảnh báo (°C, ESP32 nhân `100`).
* `save_flash`: `true` → yêu cầu STM32 ghi cấu hình vào Flash nội giữ qua mất điện; `false` → chỉ áp dụng tạm trên RAM để test nhanh.

---

### D. `khtn/daq_giahuy/config/ack` (STM32 → ESP32 → Web)
```json
{
  "req_id": 5,
  "status": "OK",
  "err_code": 0,
  "saved_flash": true
}
```
* `status`: `"OK"` (STM32 trả `PROTO_MSG_ACK`), `"NACK"` (STM32 trả `PROTO_MSG_NACK`), hoặc `"TIMEOUT"` (ESP32 retry 3 lần không thấy STM32 phản hồi).
* `err_code`: `0` nếu OK; khác `0` là mã lỗi parser (`2`: LEN, `3`: CRC, `4`: EOF) hoặc `255` (Timeout).
* `saved_flash`: `true` nếu cấu hình đã được ghi xuống Flash STM32.

---

## 4. Luồng tương tác 2 chiều End-to-End

```text
[Web Dashboard] ──(MQTT: config/set)──► [ESP32-S] ──(UART2: 0x04 SENSOR_CONFIG)──► [STM32F103]
                                                                                       │
                                                                    (Áp dụng RAM + ghi Flash nếu save_flash=1)
                                                                    (In log cấu hình mới ra PC Console COM18)
                                                                                       │
[Web Dashboard] ◄──(MQTT: config/ack)── [ESP32-S] ◄──(UART2: 0x06 ACK)─────────────────┘
```
