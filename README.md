# BLE–UART Data Acquisition System

Đồ án môn học **Thu nhận dữ liệu và Giao tiếp máy tính** — hệ thống thu nhận dữ liệu BLE Advertising 2 chiều giữa 2 vi điều khiển (ESP32-S ↔ STM32F103C8T6) sử dụng giao thức tự định nghĩa (CRC-8 + ACK/NACK) và cơ chế **Vùng đệm vòng (Ring Buffer) + Ngắt UART (`RXNE`/`TXE`)**, hiển thị kết quả lên PC Console.

---

## 1. Kiến trúc hệ thống (Đã chạy thông luồng thực tế)

```text
[iPhone: LightBlue]
       │  BLE Advertising (Local Name: "SV:<MSSV>:<Name>")
       ▼
[MCU1: ESP32-S]  ──(Arduino IDE, BLE Active Scan, NodeMCU-32S)
       │ ▲
       │ │  UART 2 chiều (3.3V, 115200 8N1) + Protocol tự định nghĩa (CRC-8 + ACK/NACK)
       ▼ │
[MCU2: STM32F103C8T6]  ──(STM32CubeIDE, Ring Buffer + Ngắt USART2 RXNE/TXE)
       │  UART (USART1) qua USB-TTL CH340
       ▼
[PC Console]  ──(Hiển thị thông tin sinh viên & trạng thái gói tin)
```

---

## 2. Cấu trúc thư mục

```text
ble-uart-daq-system/
├── docs/
│   ├── hardware_wiring.md                # Sơ đồ nối dây ESP32 <-> STM32 <-> CH340 & setup LightBlue iOS
│   ├── protocol_spec.md                  # Đặc tả khung truyền, CRC-8 & mã giả Encode / State Machine Decode
│   ├── ring_buffer_and_isr_design.md     # Thiết kế Ring Buffer (SPSC) & mã giả Ngắt UART RXNE/TXE
│   ├── stm32_clone_flashing_guide.md     # Chẩn đoán & nạp chip STM32F103 clone bằng OpenOCD CLI
│   └── cross_platform_scripting_guide.md # Phương pháp viết script build/test đa nền tảng bằng Python
├── common/                               # Thư viện C99 thuần dùng chung cho cả ESP32 và STM32
│   ├── ring_buffer/
│   │   ├── ring_buffer.h / ring_buffer.c
│   └── protocol/
│       ├── crc8.h / crc8.c
│       └── protocol.h / protocol.c
├── firmware/
│   ├── esp32_mcu1/                       # MCU1: ESP32-S (Arduino IDE)
│   │   └── esp32_ble_gateway/
│   │       └── esp32_ble_gateway.ino     # BLE Active Scan -> Encode -> UART2 -> Nhận ACK/NACK
│   └── stm32_mcu2/                       # MCU2: STM32F103C8T6 (STM32CubeIDE)
│       └── mcu2_ble_fw/
│           ├── Core/Inc/uart2_driver.h   # Driver USART2 (LL + RX/TX Ring Buffer)
│           ├── Core/Src/uart2_driver.c
│           ├── Core/Src/main.c           # Giải mã State Machine -> PC Console + trả ACK/NACK
│           └── openocd_clone.cfg         # Cấu hình OpenOCD cho chip STM32F103 clone
├── tests/                                # Unit test C99 thuần chạy trên PC
│   └── common/
│       ├── tb_ring_buffer.c
│       └── tb_protocol.c
├── scripts/                              # Script tự động hóa đa nền tảng
│   └── run_tb.py                         # Build & chạy unit test trên Linux / CMD / PowerShell / Git Bash
└── pc_console/                           # Công cụ Serial Console / Python mở rộng (Giai đoạn 2)
```

---

## 3. Hướng dẫn chạy nhanh (Quick Start)

### A. Chạy Unit Test thư viện `common/` trên PC
Yêu cầu Python 3 và `gcc`/`cc`/`clang` trong `PATH` (chạy như nhau trên CMD, PowerShell, Git Bash, Linux):
```bash
python scripts/run_tb.py                # Build & chạy toàn bộ unit test (ring_buffer + protocol)
python scripts/run_tb.py ring_buffer    # Chạy riêng ring_buffer
python scripts/run_tb.py protocol       # Chạy riêng protocol (CRC-8 + Encode + Parser)
python scripts/run_tb.py --clean        # Xóa thư mục build/
```

### B. Build & Nạp MCU2 (STM32F103C8T6)
1. Mở project `firmware/stm32_mcu2/mcu2_ble_fw` trong **STM32CubeIDE**, kiểm tra `#define ENABLE_LOOPBACK_TEST 0` trong `Core/Src/main.c`, bấm **`Ctrl + B`** để Build.
2. Nạp bằng OpenOCD CLI theo hướng dẫn trong `docs/stm32_clone_flashing_guide.md`.

### C. Build & Nạp MCU1 (ESP32-S)
1. Nếu vừa clone repo mới, tạo Directory Junction liên kết `common/` vào sketch (xem `firmware/esp32_mcu1/README.md`).
2. Mở `firmware/esp32_mcu1/esp32_ble_gateway/esp32_ble_gateway.ino` bằng **Arduino IDE**, chọn board **`NodeMCU-32S`** và nạp vào ESP32-S.

### D. Kiểm thử toàn luồng
1. Nối dây theo `docs/hardware_wiring.md` (ESP32 `GPIO17 → PA3`, `GPIO16 ← PA2`, **chung `GND`**, STM32 `PA9/PA10 ↔ CH340`).
2. Trên iPhone mở **LightBlue** → bật Virtual Device có `Local Name` = `SV:<MSSV>:<Name>` (giữ màn hình sáng).
3. Mở Serial Terminal ở cổng COM của CH340 (`115200 8N1`) để xem `[STUDENT] SEQ=... | DATA=...` và cổng COM của ESP32 để xem phản hồi `[ESP32 RX] STM32 ACK | ACK_SEQ=...`.

---

## 4. Tiến độ & Lộ trình thực hiện

### Giai đoạn 1 — Thông luồng cốt lõi (Hoàn thành 100%)
- [x] **Test 1 (BLE độc lập):** iPhone LightBlue phát `SV:23207064:BuiGiaHuy` → ESP32-S Active Scan bắt chuẩn chuỗi.
- [x] **Test 2 (STM32 → PC):** Tạo project STM32CubeIDE (`USART1` HAL, `USART2` LL + NVIC, Clock 72MHz, `PC13`), nạp chip clone bằng OpenOCD CLI, LED nháy & PC Console nhận chuẩn.
- [x] **Thư viện `common/ring_buffer`:** Cài đặt 6 API lock-free SPSC + Unit Test `tb_ring_buffer.c` **PASS**.
- [x] **Thư viện `common/protocol`:** Cài đặt CRC-8 (`0x07`) + `proto_encode` + State Machine 8 trạng thái + Unit Test `tb_protocol.c` (6 kịch bản) **PASS**.
- [x] **Tích hợp MCU2 (STM32F103):** Nhúng `common/` vào STM32CubeIDE, viết `uart2_driver` (`RXNE`/`TXE`/`ORE`) + kiểm chứng Loopback `PA2 ↔ PA3` **PASS**.
- [x] **Tích hợp MCU1 (ESP32-S):** Viết `esp32_ble_gateway.ino` dùng chung `common/protocol/`, lọc `SV:`, gửi frame qua `Serial2` và giải mã `ACK`/`NACK`.
- [x] **Kiểm thử toàn hệ thống thực tế:** `iPhone → ESP32-S ↔ STM32F103 → CH340 → PC Console` chạy ổn định 2 chiều, **0% mất gói, 0 lỗi CRC/EOF**.

### Giai đoạn 2 — Mở rộng (Tùy chọn sau mốc v1.0)
- [ ] Gửi kèm `RSSI` (cường độ tín hiệu BLE) hoặc cảm biến nhiệt độ nội STM32 qua `PROTO_MSG_SENSOR_DATA`.
- [ ] Gửi lệnh điều khiển từ PC Console → STM32 → ESP32 (`START/STOP scan`, `PING`) qua `PROTO_MSG_CMD_CONTROL`.
- [ ] Viết công cụ Python Console/GUI tại `pc_console/` để hiển thị bảng, thống kê gói tin và xuất log CSV.
