# Đặc tả giao thức truyền thông & Logic xử lý (Protocol Specification)

Tài liệu mô tả chi tiết cấu trúc khung truyền, thuật toán CRC-8 và mã giả (pseudocode) của giao thức UART 2 chiều giữa **MCU1 (ESP32)** và **MCU2 (STM32F103C8T6)** — đã được cài đặt bằng C99 thuần trong `common/protocol/` và kiểm thử PASS trên PC.

---

## 1. Cấu trúc khung truyền (Frame Format)

```text
Vị trí:   0      1     2     3     4     5 .. (4+LEN)   5+LEN   6+LEN
       +------+------+-----+------+-----+--------------+-------+------+
Byte:  | 0xAA | 0x55 | SEQ | TYPE | LEN |   PAYLOAD    | CRC8  | 0x5A |
       +------+------+-----+------+-----+--------------+-------+------+
       |<-- Header ->|<----- Vùng tính CRC-8 (3+LEN) ->|       |<-EOF->|
```

* **Độ dài cố định phần khung (`PROTO_OVERHEAD`):** `7` byte.
* **Độ dài tối đa `PAYLOAD` (`PROTO_MAX_PAYLOAD`):** `64` byte → tối đa `71` byte/frame (`PROTO_MAX_FRAME_SIZE`).

| Trường | Kích thước | Giá trị / Ý nghĩa |
| :--- | :---: | :--- |
| `SOF1`, `SOF2` | 2 bytes | `0xAA`, `0x55` — đồng bộ đầu khung (2 byte giúp giảm trùng ngẫu nhiên trong dòng byte). |
| `SEQ` | 1 byte | Số thứ tự gói tin (`0..255`), dùng để ghép cặp phản hồi `ACK`/`NACK`. |
| `TYPE` | 1 byte | Mã loại bản tin (`proto_msg_type_t`). |
| `LEN` | 1 byte | Độ dài `PAYLOAD` tính theo byte (`0..64`). |
| `PAYLOAD` | `LEN` bytes | Nội dung dữ liệu theo `TYPE`. |
| `CRC8` | 1 byte | Mã kiểm tra lỗi **CRC-8** (đa thức `0x07`, init `0x00`) tính trên `3 + LEN` byte từ `SEQ` đến hết `PAYLOAD`. |
| `EOF` | 1 byte | `0x5A` — byte kết thúc khung (tránh dùng `0x0D` để không nhầm với `\r` khi debug). |

---

## 2. Bảng mã loại bản tin (`proto_msg_type_t`)

### Giai đoạn 1 — Thông luồng cốt lõi
| Mã `TYPE` | Hằng số trong C | Chiều | Nội dung `PAYLOAD` |
| :---: | :--- | :---: | :--- |
| `0x01` | `PROTO_MSG_STUDENT_DATA` | MCU1 → MCU2 | Chuỗi ASCII `<MSSV>:<Name>` (VD: `"23207064:BuiGiaHuy"`, tách từ BLE Local Name `SV:<MSSV>:<Name>`). |
| `0x06` | `PROTO_MSG_ACK` | MCU2 → MCU1 | `[ACK_SEQ (1B)]` — xác nhận STM32 đã nhận & giải mã đúng gói số `ACK_SEQ`. |
| `0x15` | `PROTO_MSG_NACK` | MCU2 → MCU1 | `[ERR_SEQ (1B)] [ERR_CODE (1B)]` — báo gói lỗi (`0x01`: CRC, `0x02`: EOF, `0x03`: LEN, `0x04`: payload sai độ dài / ngoài miền hợp lệ, `0x05`: ghi Flash lỗi). |

### Giai đoạn 2 — Mở rộng (Cảm biến + Hiệu chỉnh + Flash STM32)
| Mã `TYPE` | Hằng số trong C | Chiều | Nội dung `PAYLOAD` (Little-Endian, fixed-point) |
| :---: | :--- | :---: | :--- |
| `0x02` | `PROTO_MSG_SENSOR_DATA` | STM32 → ESP32 | **13 bytes:** `ntc_raw(u16)`, `ntc_cal_x100(i16)`, `ldr_raw(u16)`, `ldr_pct_x10(u16)`, `dht_temp_x10(i16)`, `dht_humi_x10(u16)`, `alarm_flags(u8)` (bit0: NTC vượt ngưỡng, bit1: lỗi DHT11, bit2: NTC hở/chập). |
| `0x03` | `PROTO_MSG_CMD_CONTROL` | ESP32 ↔ STM32 | Lệnh điều khiển (`0x01`: Get Config, `0x02`: Reset Default Config, `0x03`: Ping). |
| `0x04` | `PROTO_MSG_SENSOR_CONFIG` | ESP32 → STM32 | **14 bytes:** `period_ms(u16)`, `ntc_gain_x100(i16)`, `ntc_offset_x100(i16)`, `ldr_gain_x100(i16)`, `ldr_offset_x100(i16)`, `ema_alpha(u8)`, `temp_thresh_x100(i16)`, `save_flash(u8)`. |

### Giai đoạn 3 — Frame tự mô tả (App PC tự nhận cảm biến)
STM32 tự khai báo có những kênh nào; App PC (`pc_console/win32_app`) đọc khai báo đó để dựng bảng kênh, không cần biết trước. Đổi chân/thêm cảm biến: sửa `CH_TABLE` trong `main.c` STM32 rồi build lại, App không sửa gì. Frame `0x02` vẫn gửi song song cho ESP32.

| Mã `TYPE` | Hằng số trong C | Chiều | Nội dung `PAYLOAD` |
| :---: | :--- | :---: | :--- |
| `0x05` | `PROTO_MSG_SENSOR_DESC` | STM32 → PC | `[N]` + N × **11 bytes** `{ch_id, driver, pin, quantity, scale_exp(i8), name[6]}`. Gửi ở mẫu đầu sau boot và lặp lại mỗi 10 mẫu. N tối đa 5. |
| `0x07` | `PROTO_MSG_SENSOR_DATA_V2` | STM32 → PC | `[N]` + N × **4 bytes** `{ch_id, status, value(i16)}`. Giá trị thật = `value × 10^scale_exp` (lấy `scale_exp` từ DESC). `status`: `0` OK, khác 0 là lỗi đọc cảm biến. |

Mã trường trong DESC:
* `driver`: `0` VIRTUAL, `1` ANALOG, `2` DIGITAL, `3` DHT11.
* `pin`: nibble cao là port (`0`=A, `1`=B, `2`=C), nibble thấp là số chân (`0x00` = PA0, `0x10` = PB0). Macro `PROTO_PIN(port, num)`.
* `quantity`: `0` raw, `1` nhiệt độ °C, `2` ánh sáng %, `3` độ ẩm %RH, `4` điện áp V, `5` cường độ sóng dBm.

Kênh 5 `RSSI` (driver VIRTUAL): ESP32 gửi `STUDENT_DATA` dạng `<MSSV>:<Name>:<RSSI>`, STM32 lấy số sau dấu `:` cuối làm giá trị kênh 5. `status = 1` khi quá 10 s không thấy thiết bị BLE nào. Payload cũ `<MSSV>:<Name>` vẫn hợp lệ, chỉ là không có RSSI.

Ví dụ DATA_V2 (kênh 1 NTC 33.41 °C, kênh 3 DHT11 lỗi): `AA 55 08 07 09 02 01 00 0D 0D 03 01 56 01 CRC 5A`.

> **Lưu ý đóng gói đa byte (Endianness):** Mọi trường 16-bit (`uint16_t`, `int16_t`) trong `PAYLOAD` quy ước truyền theo thứ tự **Little-Endian** (byte thấp trước, byte cao sau: `lo = val & 0xFF`, `hi = (val >> 8) & 0xFF`) bằng hàm `proto_pack_*` / `proto_unpack_*` để tránh lệch padding struct giữa STM32 và ESP32.

---

## 3. Logic & Mã giả thuật toán CRC-8 (`common/protocol/crc8.c`)

* **Bản chất:** Phép chia đa thức nhị phân modulo-2 (không nhớ/mượn → phép trừ là `XOR`) giữa dữ liệu và đa thức sinh $P(x) = x^8 + x^2 + x + 1$ (`1 0000 0111`). Bit $x^8$ tự triệt tiêu khi dịch trái nên chỉ giữ 8 bit thấp `0x07`.
* **Ưu điểm so với Checksum cộng:** Phát hiện 100% lỗi 1 bit, 2 bit và cụm nhiễu liên tiếp đến 8 bit.

```text
FUNCTION crc8_compute(data, len):
    IF data == NULL AND len > 0:
        RETURN 0
    crc ← 0x00
    FOR i FROM 0 TO len - 1:
        crc ← crc XOR data[i]
        FOR bit FROM 0 TO 7:
            IF (crc AND 0x80) != 0:          // Kiểm tra MSB TRƯỚC khi dịch
                crc ← ((crc << 1) AND 0xFF) XOR 0x07
            ELSE:
                crc ← (crc << 1) AND 0xFF
    RETURN crc
```

**Vector kiểm chứng chuẩn:**
* `crc8({0x81}, 1) == 0x8E`
* `crc8({0x81, 0x8E}, 2) == 0x00` *(tính chất tự triệt tiêu khi ghép CRC vào đuôi dữ liệu)*
* `crc8("123456789", 9) == 0xF4` *(chuẩn CRC-8/SMBUS quốc tế)*

---

## 4. Logic & Mã giả Đóng gói (`proto_encode`)

```text
FUNCTION proto_encode(frame, out_buf, out_max_len):
    IF frame == NULL OR out_buf == NULL OR frame.len > PROTO_MAX_PAYLOAD:
        RETURN 0

    total_len ← PROTO_OVERHEAD + frame.len
    IF out_max_len < total_len:
        RETURN 0

    out_buf[0] ← 0xAA   // SOF1
    out_buf[1] ← 0x55   // SOF2
    out_buf[2] ← frame.seq
    out_buf[3] ← frame.type
    out_buf[4] ← frame.len

    IF frame.len > 0:
        COPY frame.payload[0 .. frame.len - 1] TO out_buf[5 ..]

    // Luôn tính CRC và ghi EOF kể cả khi frame.len == 0
    out_buf[5 + frame.len] ← crc8_compute(out_buf[2 ..], 3 + frame.len)
    out_buf[6 + frame.len] ← 0x5A   // EOF

    RETURN total_len
```

---

## 5. Logic & Mã giả Máy trạng thái giải mã (`proto_parser_feed`)

Vì UART truyền theo dòng byte rời rạc (stream), hàm giải mã chỉ nhận **từng 1 byte một** lấy từ `RX Ring Buffer` và cập nhật trạng thái trong `proto_parser_t`:

```text
WAIT_SOF1 ──(0xAA)──► WAIT_SOF2 ──(0x55)──► READ_SEQ ──► READ_TYPE ──► READ_LEN
  ▲  ▲                  │   │                                             │
  │  └──(byte khác)─────┘   └─(0xAA: giữ nguyên WAIT_SOF2)                │
  │                                         ┌────(LEN == 0)───────────────┤
  │                                         ▼                             ▼ (1..64)
  │                                     READ_CRC ◄────────────────── READ_PAYLOAD
  │                                         │                        (lặp LEN lần)
  │                                         ▼
  └──────────────(luôn reset)────────── READ_EOF ──► Kiểm tra EOF & CRC8
                                                     ├─ Đúng: xuất out_frame, trả OK
                                                     └─ Sai:  trả ERR_EOF / ERR_CRC
```

```text
FUNCTION proto_parser_feed(parser, byte, out_frame):
    IF parser == NULL:
        RETURN INCOMPLETE

    SWITCH parser.state:
        CASE WAIT_SOF1:
            IF byte == 0xAA:
                parser.state ← WAIT_SOF2

        CASE WAIT_SOF2:
            IF byte == 0x55:
                parser.state ← READ_SEQ
            ELSE IF byte == 0xAA:
                parser.state ← WAIT_SOF2     // Bẫy 0xAA 0xAA 0x55: không nuốt mất SOF1 mới
            ELSE:
                parser.state ← WAIT_SOF1

        CASE READ_SEQ:
            parser.frame.seq ← byte
            parser.state ← READ_TYPE

        CASE READ_TYPE:
            parser.frame.type ← byte
            parser.state ← READ_LEN

        CASE READ_LEN:
            IF byte > PROTO_MAX_PAYLOAD:
                parser.state ← WAIT_SOF1
                RETURN ERR_LEN
            parser.frame.len ← byte
            parser.payload_idx ← 0
            IF byte == 0:
                parser.state ← READ_CRC      // Gói không payload nhảy thẳng tới CRC
            ELSE:
                parser.state ← READ_PAYLOAD

        CASE READ_PAYLOAD:
            parser.frame.payload[parser.payload_idx] ← byte
            parser.payload_idx ← parser.payload_idx + 1
            IF parser.payload_idx >= parser.frame.len:
                parser.state ← READ_CRC

        CASE READ_CRC:
            parser.rx_crc ← byte
            parser.state ← READ_EOF

        CASE READ_EOF:
            parser.state ← WAIT_SOF1         // Luôn reset trước khi thoát
            IF byte != 0x5A:
                RETURN ERR_EOF

            crc_buf ← [seq, type, len, payload[0 .. len - 1]]
            IF parser.rx_crc != crc8_compute(crc_buf, 3 + len):
                RETURN ERR_CRC

            IF out_frame != NULL:
                *out_frame ← parser.frame
            RETURN OK

        DEFAULT:
            parser.state ← WAIT_SOF1

    RETURN INCOMPLETE
```

---

## 6. Luồng trao đổi 2 chiều giữa ESP32 và STM32

```text
  iPhone (LightBlue)            MCU1 (ESP32)                  MCU2 (STM32F103)             PC Console
         │                           │                               │                          │
         │-- BLE Adv: SV:ID:Name --->│ (Active Scan + lọc tiền tố)   │                          │
         │                           │──[STUDENT_DATA, seq=N, CRC]──►│ (RXNE ISR -> rx_rb)      │
         │                           │                               │ (main: pop -> parser)    │
         │                           │                               │──"ID | Name | SEQ"──────►│
         │                           │◄──[ACK, payload=N, CRC]───────│ (tx_rb -> TXE ISR)       │
```
* Nếu STM32 nhận gói bị nhiễu (`ERR_CRC` / `ERR_EOF` / `ERR_LEN`), STM32 đẩy frame `PROTO_MSG_NACK` vào `tx_rb` gửi về ESP32 và ghi log báo lỗi lên PC Console.
