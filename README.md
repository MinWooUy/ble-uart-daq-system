# BLE–UART Data Acquisition System

Đồ án môn học **Thu nhận dữ liệu và Giao tiếp máy tính** — hệ thống thu nhận dữ liệu BLE Advertising và đa cảm biến trên kiến trúc **2 vi điều khiển (ESP32-S ↔ STM32F103C8T6)** sử dụng giao thức tự định nghĩa (CRC-8 + ACK/NACK), cơ chế **Vùng đệm vòng (Ring Buffer) + Ngắt UART**, lưu cấu hình hiệu chuẩn trên **Flash nội STM32**, và giao tiếp 2 chiều với **PC Console / App PC qua USB-TTL CH340 (offline 100%)**.

---

## 1. Kiến trúc hệ thống (Mức 2 — Chuẩn DAQ Offline)

```text
[iPhone: LightBlue]
       │  BLE Advertising (Local Name: "SV:<MSSV>:<Name>")
       ▼
[MCU1: ESP32-S]  ──(Arduino IDE, NimBLE Active Scan + RSSI)
       │ ▲
       │ │  UART2 2 chiều (3.3V, 115200 8N1) + Protocol v2 (CRC-8 + ACK/NACK)
       ▼ │
[NTC PA0 + LDR PA1 + DHT11 PB0] ──► [MCU2: STM32F103C8T6] ◄──► [Flash nội 0x0800F800]
                                      (RingBuf + Ngắt)         (Lưu tham số hiệu chuẩn)
                                           │ ▲
                             UART1 (CH340) │ │ (Log [STUDENT]/[SENSOR]/[CFG] ↑ | Lệnh hiệu chỉnh ↓)
                                           ▼ │
                                  [PC Console / App PC GUI]
                               (Live Cards + Đồ thị + SQLite/CSV)
```

Sơ đồ khối chi tiết (phần cứng, firmware, sequence, state machine, bản đồ module) bằng Mermaid: [`docs/architecture.md`](docs/architecture.md).

---

## 2. Cấu trúc thư mục

```text
ble-uart-daq-system/
├── docs/
│   ├── architecture.md                   # Block diagram Mermaid: phần cứng, firmware, sequence, FSM, bản đồ module
│   ├── diagrams/                         # Bản .mmd + .svg của các sơ đồ trong architecture.md
│   ├── hardware_wiring.md                # Sơ đồ nối dây ESP32 <-> STM32 <-> CH340, LightBlue & 3 cảm biến
│   ├── protocol_spec.md                  # Đặc tả khung truyền v1/v2, CRC-8 & mã giả Encode / Decode
│   ├── ring_buffer_and_isr_design.md     # Thiết kế Ring Buffer (SPSC) & mã giả Ngắt UART RXNE/TXE
│   ├── phase2_team_plan.md               # Kế hoạch Giai đoạn 2 (Mức 2: App PC qua UART) & phân việc 3 TV
│   ├── stm32_clone_flashing_guide.md     # Chẩn đoán & nạp chip STM32F103 clone bằng OpenOCD CLI
│   ├── cross_platform_scripting_guide.md # Phương pháp viết script build/test đa nền tảng bằng Python
│   └── mqtt_api_spec.md                  # (Tham khảo) Đặc tả MQTT/JSON cũ của nhánh Web Dashboard
├── common/                               # Thư viện C99 thuần dùng chung cho cả ESP32 và STM32
│   ├── ring_buffer/
│   │   └── ring_buffer.h / ring_buffer.c # Vùng đệm vòng lock-free SPSC
│   ├── protocol/
│   │   ├── crc8.h / crc8.c               # CRC-8 (đa thức 0x07)
│   │   └── protocol.h / protocol.c       # Frame v2, State Machine 8 trạng thái, pack/unpack LE
│   ├── storage/
│   │   └── flash_storage.h / flash_storage.c # Lưu/đọc cấu hình cảm biến trên Flash (Magic + CRC-8)
│   └── sensor/
│       └── sensor_calc.h / sensor_calc.c # NTC °C, LDR %, hiệu chuẩn tuyến tính, EMA, giải mã DHT11, cảnh báo
├── firmware/
│   ├── esp32_mcu1/                       # MCU1: ESP32-S (Arduino IDE)
│   │   └── esp32_ble_gateway/
│   │       └── esp32_ble_gateway.ino     # NimBLE Active Scan + RSSI -> UART2 Protocol v2
│   └── stm32_mcu2/                       # MCU2: STM32F103C8T6 (STM32CubeIDE)
│       └── mcu2_ble_fw/
│           ├── Core/Inc/uart2_driver.h   # Driver USART2 (LL + RX/TX Ring Buffer)
│           ├── Core/Src/uart2_driver.c
│           ├── Core/Inc/sensor_driver.h  # Driver đọc NTC/LDR (ADC1) + DHT11 (PB0/TIM2)
│           ├── Core/Src/sensor_driver.c
│           ├── Core/Src/main.c           # Parser + Cảm biến + Flash nội + Log PC Console
│           └── openocd_clone.cfg         # Cấu hình OpenOCD cho chip STM32F103 clone
├── tests/                                # Unit test C99 thuần chạy trên PC
│   └── common/
│       ├── tb_ring_buffer.c
│       ├── tb_protocol.c
│       ├── tb_flash_storage.c            # Giả lập Flash F1 + cắt điện giữa chừng
│       └── tb_sensor_calc.c              # Công thức NTC/LDR, hiệu chuẩn, EMA, DHT11, cảnh báo
├── scripts/                              # Script tự động hóa đa nền tảng
│   └── run_tb.py                         # Build & chạy toàn bộ unit test trên Linux / CMD / PowerShell / Git Bash
├── pc_console/                           # App PC GUI qua UART (đang phát triển) + SQLite/CSV logger
│   └── win32_app/                        # DAQ Viewer: C thuần + Win32 + GDI + SQLite, tự nhận cảm biến qua SENSOR_DESC
└── web_dashboard/                        # (Tham khảo) Bản Web Dashboard MQTT từ nhánh TV3
```

---

## 3. Hướng dẫn chạy nhanh (Quick Start)

### A. Chạy Unit Test thư viện `common/` trên PC
Yêu cầu Python 3 và `gcc`/`cc`/`clang` trong `PATH` (chạy như nhau trên CMD, PowerShell, Git Bash, Linux):
```bash
python scripts/run_tb.py                # Build & chạy toàn bộ 4 bộ unit test
python scripts/run_tb.py ring_buffer    # Chạy riêng ring_buffer
python scripts/run_tb.py protocol       # Chạy riêng protocol (CRC-8 + Encode + Parser + v2 pack/unpack)
python scripts/run_tb.py flash_storage  # Chạy riêng flash_storage (lưu cấu hình + cắt điện)
python scripts/run_tb.py sensor_calc    # Chạy riêng sensor_calc (công thức cảm biến)
python scripts/run_tb.py --clean        # Xóa thư mục build/
```

### B. Build & Nạp MCU2 (STM32F103C8T6)
1. Mở project `firmware/stm32_mcu2/mcu2_ble_fw` trong **STM32CubeIDE**, kiểm tra `#define ENABLE_LOOPBACK_TEST 0` trong `Core/Src/main.c`, bấm **`Ctrl + B`** để Build.
2. Nạp bằng OpenOCD CLI theo hướng dẫn trong `docs/stm32_clone_flashing_guide.md`.

### C. Build & Nạp MCU1 (ESP32-S)
1. Nếu vừa clone repo mới, tạo Directory Junction liên kết `common/` vào sketch (xem `firmware/esp32_mcu1/README.md`).
2. Cài thư viện **`NimBLE-Arduino`** (`v2.6.x`) trong Arduino IDE.
3. Mở `firmware/esp32_mcu1/esp32_ble_gateway/esp32_ble_gateway.ino`, chọn board **`ESP32 Dev Module`**, Partition **`Huge APP (3MB No OTA/1MB SPIFFS)`** và nạp vào ESP32-S.

### D. Kiểm thử toàn luồng
1. Nối dây theo `docs/hardware_wiring.md` (ESP32 `GPIO17 → PA3`, `GPIO16 ← PA2`, **chung `GND`**, STM32 `PA9/PA10 ↔ CH340`, cảm biến NTC `PA0` / LDR `PA1` / DHT11 `PB0`).
2. Trên iPhone mở **LightBlue** → bật Virtual Device có `Local Name` = `SV:<MSSV>:<Name>` (giữ màn hình sáng).
3. Mở Serial Terminal ở cổng COM của CH340 (`115200 8N1`) để xem `[CFG]`, `[STUDENT]`, `[SENSOR]` (và App PC GUI sau khi hoàn thiện `pc_console/uart_pc_app.py`).

---

## 4. Tiến độ & Lộ trình thực hiện

### Giai đoạn 1 — Thông luồng cốt lõi (Hoàn thành 100%)
- [x] **Test 1 (BLE độc lập):** iPhone LightBlue phát `SV:23207064:BuiGiaHuy` → ESP32-S Active Scan bắt chuẩn chuỗi.
- [x] **Test 2 (STM32 → PC):** Project STM32CubeIDE (`USART1` HAL, `USART2` LL + NVIC, Clock 72MHz, `PC13`), nạp chip clone bằng OpenOCD CLI.
- [x] **Thư viện `common/ring_buffer` & `common/protocol`:** Đầy đủ API + Unit Test trên PC **PASS**.
- [x] **Tích hợp 2 MCU & chạy thực tế:** `iPhone → ESP32-S ↔ STM32F103 → CH340 → PC Console` ổn định 2 chiều, **0% mất gói, 0 lỗi CRC/EOF**.

### Giai đoạn 2 — Cảm biến + Flash STM32 + App PC qua UART CH340 (Mức 2)
*(Xem chi tiết phân chia công việc & giao thức lệnh tại [`docs/phase2_team_plan.md`](docs/phase2_team_plan.md))*
- [x] **Thư viện `common/` v2:** `protocol` v2 (pack/unpack `SENSOR_DATA` 13B & `SENSOR_CONFIG` 14B), `sensor_calc`, `flash_storage` — **4/4 Unit Test PASS**.
- [x] **STM32 cảm biến & Flash nội:** Driver NTC (`PA0`), LDR (`PA1`), DHT11 (`PB0` + `TIM2`), lọc EMA, cảnh báo LED `PC13`, lưu cấu hình tại `0x0800F800` (linker `62K`).
- [x] **ESP32-S NimBLE:** Chuyển sang `NimBLE-Arduino` non-blocking + đọc `RSSI` + giải mã `ACK`/`NACK`/`SENSOR_DATA` từ `UART2`.
- [ ] **Kiểm chứng phần cứng thật bản `main`:** Build & nạp STM32 mới (NTC/LDR/DHT11 + Flash) + ESP32 NimBLE, xác nhận log `[SENSOR]` + `[STUDENT]` trên `COM18`.
- [ ] **ESP32 gửi kèm `RSSI`:** Đóng gói payload `STUDENT_DATA` dạng `<MSSV>:<Name>:<RSSI>` sang STM32 để PC hiển thị luôn cường độ sóng BLE.
- [ ] **STM32 nhận lệnh từ PC qua `USART1` (`PA10`):** Bật ngắt `USART1 RX` + Ring Buffer để nhận `GET` / `SET ...` / `RESET` hiệu chỉnh tham số & lưu Flash trực tiếp từ App PC.
- [ ] **App PC GUI (`pc_console/uart_pc_app.py`):** Giao diện Python (`tkinter` + `pyserial` + `sqlite3`) hiển thị Live Cards, đồ thị thời gian thực, bảng điểm danh BLE, Form hiệu chỉnh tham số và xuất CSV.
- [x] **Frame tự mô tả + App Win32 (`pc_console/win32_app`):** STM32 gửi `SENSOR_DESC 0x05` + `SENSOR_DATA_V2 0x07`; App C/Win32/GDI/SQLite tự dựng bảng kênh, đồ thị realtime, lịch sử, cảnh báo, xuất CSV (đã chạy thử chế độ giả lập).
