# Kế hoạch Giai đoạn 2 — Mức 2 (2 MCU + Cảm biến + Flash + App PC qua UART)

Nhóm thống nhất chuyển Giai đoạn 2 sang kiến trúc **DAQ Offline 100% qua USB-TTL CH340** (`iPhone BLE → ESP32-S ↔ STM32F103 ↔ App PC GUI`) để đảm bảo độ ổn định tuyệt đối khi demo bảo vệ (không phụ thuộc Wi-Fi 2.4 GHz / Hotspot hay MQTT Broker).

*(Thư mục `web_dashboard/` và `docs/mqtt_api_spec.md` của hướng MQTT trước đó được giữ lại làm tài liệu tham khảo và tái sử dụng phần SQLite/CSV).*

---

## 1. Luồng hệ thống Mức 2

```text
[iPhone: LightBlue] ──(BLE Adv)──► [MCU1: ESP32-S]
                                    (NimBLE + RSSI)
                                          │ ▲
                           UART2 (Proto)  │ │ (ACK/NACK + SENSOR_DATA)
                                          ▼ │
[NTC PA0 + LDR PA1 + DHT11 PB0] ──► [MCU2: STM32F103C8T6] ◄──► [Flash nội 0x0800F800]
                                      (RingBuf + Ngắt)
                                          │ ▲
                            UART1 (CH340) │ │ (Log cấu trúc ↑ | Lệnh GET/SET/RESET ↓)
                                          ▼ │
                                 [App PC GUI (Python)]
                          (Live Cards + Đồ thị + Form hiệu chỉnh + SQLite/CSV)
```

---

## 2. Hợp đồng giao tiếp `STM32 ↔ App PC` qua `USART1` (CH340, `115200 8N1`)

### A. Chiều lên (`STM32 → PC`) — Đã cài sẵn trong `Core/Src/main.c`
Giữ định dạng văn bản có cấu trúc để **vừa xem trực tiếp bằng Serial Terminal thuần, vừa parse dễ bằng Python**:
* `[CFG] FLASH period=... ntc=.../... ldr=.../... alpha=... thresh=...` *(hoặc `DEFAULT` / `SET` / `SET+SAVED` / `CUR` / `INVALID`)*
* `[STUDENT] SEQ=<seq> | DATA=<MSSV>:<Name>:<RSSI>` *(bước nâng cấp thêm `:<RSSI>` từ ESP32)*
* `[SENSOR] NTC raw=<u16> T=<xx.xx>C | LDR raw=<u16> L=<xx.x>% | DHT T=<xx.x>C H=<xx.x>% | alarm=0x<XX>`

### B. Chiều xuống (`App PC → STM32`) — Cần bổ sung trên `USART1 RX` (`PA10`)
Mỗi lệnh kết thúc bằng `\n` (`\r\n` đều chấp nhận):

| Lệnh gửi từ PC | Tác dụng trên STM32 | Phản hồi STM32 gửi lại `USART1` |
| :--- | :--- | :--- |
| `GET\n` | Hỏi cấu hình đang áp dụng (dùng lúc App PC vừa mở cổng COM) | `[CFG] CUR period=... ntc=.../... ldr=.../... alpha=... thresh=...` |
| `SET <period> <ntc_g> <ntc_o> <ldr_g> <ldr_o> <alpha> <thresh> <save>\n` | Cập nhật `g_cfg` (fixed-point `x100` như `protocol_spec.md`), kiểm tra `cfg_is_valid()`, ghi Flash nếu `save == 1` | `[CFG] SET+SAVED ...` / `[CFG] SET ...` / `[CFG] INVALID` / `[CFG] FLASH WRITE FAIL` |
| `RESET\n` | Khôi phục `CFG_DEFAULT` và ghi lại vào Flash | `[CFG] SET+SAVED ...` |

---

## 3. Hiện trạng & Phân chia các việc còn lại cho 3 thành viên

### Đã hoàn thành & đã merge vào `main` (`d032b9e`)
- [x] `common/` v2 (`ring_buffer`, `protocol` v2, `sensor_calc`, `flash_storage`) + **4/4 Unit Test PASS**.
- [x] STM32 đọc NTC (`PA0`), LDR (`PA1`), DHT11 (`PB0` + `TIM2`), tính hiệu chuẩn/EMA, lưu Flash `0x0800F800` (linker `62K`).
- [x] ESP32-S đã chuyển sang `NimBLE` non-blocking, gỡ bỏ Wi-Fi/MQTT, sẵn sàng nhận `ACK`/`NACK`/`SENSOR_DATA`.

### Việc còn lại (tách nhánh mới từ `main` để làm song song)

#### Thành viên 1 — STM32 (`nhánh: feat/stm32-uart1-cmd`)
1. Bật **`USART1 global interrupt`** trong `.ioc`, thêm driver nhận `USART1` (tái sử dụng `ring_buffer_t` cho `usart1_rx_rb` tương tự `uart2_driver.c`).
2. Trong `main.c`: gom từng byte `usart1_rx_rb` tới ký tự `\n` → viết hàm `handle_pc_command(const char *line)` xử lý 3 lệnh `GET`, `SET ...`, `RESET` (tận dụng lại `cfg_is_valid()`, `flash_storage_save()`, `print_cfg()`).
3. Test trực tiếp bằng Serial Terminal (gõ tay `GET`, `SET 500 100 0 100 0 30 3500 1`, rút nguồn cắm lại kiểm tra `[CFG] FLASH ...`).

#### Thành viên 2 — ESP32-S & Tích hợp phần cứng (`nhánh: feat/esp32-rssi-integration`)
1. Build + nạp bản `main` hiện tại lên cả STM32 (bằng OpenOCD CLI) và ESP32-S (Arduino IDE) để kiểm chứng phần cứng thật (đọc NTC/LDR/DHT11 + ghi Flash trên chip clone).
2. Trong `esp32_ble_gateway.ino`: đính kèm `RSSI` vào chuỗi gửi sang STM32 theo định dạng `<MSSV>:<Name>:<RSSI>` (VD `"23207064:BuiGiaHuy:-58"`).
3. Phối hợp test toàn luồng `iPhone → ESP32 ↔ STM32 ↔ App PC`.

#### Thành viên 3 — App PC GUI qua UART (`nhánh: feat/pc-uart-app`)
1. Xây dựng `pc_console/uart_pc_app.py` dùng Python (`tkinter` + `pyserial` + `sqlite3`, cập nhật `pc_console/requirements.txt` thêm `pyserial`).
2. Các khối chức năng trên giao diện:
   * **Kết nối COM:** Tự quét cổng COM (`serial.tools.list_ports`), chọn `115200`, nút Kết nối/Ngắt (vừa kết nối tự gửi `GET\n`).
   * **Live Cards & Cảnh báo:** Hiển thị NTC (Raw & °C), LDR (Raw & %), DHT11 (°C & %), cảnh báo đủ 3 bit `alarm` (bit0: NTC quá nhiệt, bit1: lỗi DHT11, bit2: NTC hở/chập).
   * **Đồ thị Real-time:** Vẽ đồ thị trượt 50 mẫu gần nhất (NTC vs DHT11 và LDR %).
   * **Bảng Điểm danh BLE + Lưu trữ:** Bảng `MSSV | Họ tên | RSSI (dBm) | Thời gian`, tự lưu vào `pc_console/daq_history.db` (tái sử dụng schema SQLite từ `mqtt_db_logger.py`) + nút **Xuất CSV**.
   * **Form Hiệu chỉnh tham số:** Các ô nhập + checkbox `Lưu Flash STM32` + nút **Áp dụng** (`SET ...`) & **Mặc định** (`RESET`), kèm hộp **Console Log thô** để quan sát trực tiếp dòng UART gốc.

---

## 4. Kịch bản kiểm thử Demo bảo vệ
1. Mở App PC chọn `COM` của CH340 → bấm **Kết nối** → Form tự đồng bộ thông số đang lưu trên STM32 qua lệnh `GET`.
2. Bật LightBlue trên iPhone (`SV:23207064:BuiGiaHuy`) → bảng sinh viên trên App PC nhảy tên + `RSSI` (đưa iPhone gần/xa thấy `RSSI` thay đổi).
3. Che quang trở LDR / chạm tay vào NTC → đồ thị trên App PC phản ứng tức thời; hạ ngưỡng nhiệt thấp hơn nhiệt phòng → LED `PC13` trên STM32 nháy nhanh 100ms và App PC báo đỏ.
4. Sửa `period_ms = 500`, `ntc_offset = -1.5`, tích `Lưu Flash` → bấm **Áp dụng** → STM32 phản hồi `[CFG] SET+SAVED ...`. **Rút nguồn STM32 cắm lại** → cấu hình mới vẫn giữ nguyên!
