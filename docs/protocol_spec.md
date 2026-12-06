# Đặc tả giao thức truyền thông (Protocol Specification)

Tài liệu này là khung thiết kế gợi ý cho giao tiếp UART 2 chiều giữa **MCU1 (ESP32)** và **MCU2 (STM32F103C8T6)**. Bạn có thể điều chỉnh chi tiết trước khi bắt đầu code tại `common/protocol/`.

---

## 1. Cấu trúc khung truyền (Frame Format)

```text
+------+------+------+------+------+--------------------+-------+------+
| SOF1 | SOF2 | SEQ  | TYPE | LEN  |      PAYLOAD       | CRC8  | EOF  |
+------+------+------+------+------+--------------------+-------+------+
  1B     1B     1B     1B     1B       0 .. MAX_LEN B      1B      1B
```

| Trường | Kích thước | Giá trị / Ý nghĩa |
| :--- | :---: | :--- |
| `SOF1`, `SOF2` | 2 bytes | Byte bắt đầu khung, ví dụ `0xAA`, `0x55` (dùng 2 byte giảm xác suất trùng ngẫu nhiên). |
| `SEQ` | 1 byte | Số thứ tự gói tin (`0x00`..`0xFF`, tăng dần mỗi lần gửi) để khớp với `ACK`/`NACK`. |
| `TYPE` | 1 byte | Loại bản tin (xem bảng mục 2). |
| `LEN` | 1 byte | Độ dài của `PAYLOAD` tính theo byte (`0`..`64`). |
| `PAYLOAD` | `LEN` bytes | Dữ liệu thực tế tùy theo `TYPE`. |
| `CRC8` | 1 byte | Mã kiểm tra lỗi **CRC-8** (ví dụ đa thức `0x07`) tính trên vùng `[SEQ, TYPE, LEN, PAYLOAD...]`. |
| `EOF` | 1 byte | Byte kết thúc khung, ví dụ `0x0D` hoặc `0x5A`. |

---

## 2. Bảng mã loại bản tin (`TYPE`)

### Giai đoạn 1 (Thông luồng cốt lõi)
| Mã `TYPE` | Tên | Chiều | Nội dung `PAYLOAD` |
| :---: | :--- | :---: | :--- |
| `0x01` | `MSG_STUDENT_DATA` | MCU1 → MCU2 | `[ID_LEN (1B)] [ID_STR...] [NAME_LEN (1B)] [NAME_STR...]` *(hoặc thêm `RSSI (1B, int8)`)* |
| `0x06` | `MSG_ACK` | MCU2 → MCU1 | `[ACK_SEQ (1B)]` — xác nhận đã nhận đúng gói có số thứ tự `ACK_SEQ`. |
| `0x15` | `MSG_NACK` | MCU2 → MCU1 | `[ERR_SEQ (1B)] [ERR_CODE (1B)]` — báo lỗi (`0x01`: sai CRC, `0x02`: sai độ dài/khung). |

### Giai đoạn 2 (Chừa sẵn để mở rộng)
| Mã `TYPE` | Tên | Chiều | Nội dung `PAYLOAD` |
| :---: | :--- | :---: | :--- |
| `0x02` | `MSG_SENSOR_DATA` | MCU1 ↔ MCU2 | Giá trị cảm biến (nhiệt độ, ADC, RSSI...). |
| `0x03` | `MSG_CMD_CONTROL` | MCU2 → MCU1 | Lệnh điều khiển từ PC (`0x01`: Start Scan, `0x02`: Stop Scan, `0x03`: Ping). |

---

## 3. Nguyên lý giải mã bằng State Machine (Parser)

Bên nhận đọc **từng byte một** từ `RX Ring Buffer` và chuyển trạng thái:

```text
WAIT_SOF1 ──(0xAA)──► WAIT_SOF2 ──(0x55)──► READ_SEQ ──► READ_TYPE ──► READ_LEN
                                                                           │
    ┌──────────────────────(LEN == 0)──────────────────────────────────────┤
    ▼                                                                      ▼ (LEN > 0)
READ_CRC ◄────────────────────────────────────────────────────────── READ_PAYLOAD
    │
    ▼
READ_EOF ──► Kiểm tra CRC & EOF ──► Hợp lệ: Gọi callback + gửi ACK
                                └── Lỗi:    Đếm lỗi + gửi NACK, reset về WAIT_SOF1
```

*Lưu ý quan trọng:*
- Nếu ở `WAIT_SOF2` gặp lại `0xAA` thì giữ nguyên ở `WAIT_SOF2` (tránh nuốt mất byte `SOF1` của khung kế tiếp).
- Kiểm tra `LEN <= MAX_PAYLOAD_LEN` ngay tại trạng thái `READ_LEN` để chống tràn mảng.
