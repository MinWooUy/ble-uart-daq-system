# BLE–UART Data Acquisition System

Đồ án môn học **Thu nhận dữ liệu và Giao tiếp máy tính**.

## 1. Kiến trúc hệ thống

```text
[iPhone: LightBlue]
       │  BLE Advertising (Local Name: "SV:<MSSV>:<Name>")
       ▼
[MCU1: ESP32-S]  ──(Arduino IDE, BLE Active Scan)
       │ ▲
       │ │  UART 2 chiều (3.3V, 115200 8N1) + Protocol tự định nghĩa (CRC-8 + ACK/NACK)
       ▼ │
[MCU2: STM32F103C8T6]  ──(STM32CubeIDE, Ring Buffer + Ngắt RXNE/TXE)
       │  UART (USART1) qua USB-TTL CH340
       ▼
[PC Console]  ──(Hiển thị thông tin sinh viên & trạng thái gói tin)
```

---

## 2. Cấu trúc thư mục

```text
ble-uart-daq-system/
├── docs/
│   ├── hardware_wiring.md               # Sơ đồ nối dây ESP32 <-> STM32 <-> CH340 & setup LightBlue iOS
│   ├── protocol_spec.md                 # Đặc tả khung truyền, CRC-8 & mã giả Encode / State Machine Decode
│   ├── ring_buffer_and_isr_design.md    # Thiết kế Ring Buffer (SPSC) & mã giả Ngắt UART RXNE/TXE
│   ├── stm32_clone_flashing_guide.md    # Chẩn đoán & nạp chip STM32F103 clone bằng OpenOCD CLI
│   └── cross_platform_scripting_guide.md # Phương pháp viết script build/test đa nền tảng bằng Python
├── common/                              # Thư viện C99 thuần dùng chung cho cả ESP32 và STM32
│   ├── ring_buffer/
│   │   ├── ring_buffer.h
│   │   └── ring_buffer.c
│   └── protocol/
│       ├── crc8.h / crc8.c
│       └── protocol.h / protocol.c
├── firmware/
│   ├── esp32_mcu1/                      # MCU1: ESP32-S (Arduino IDE)
│   │   └── esp32_ble_gateway/           # Đặt file esp32_ble_gateway.ino tại đây
│   └── stm32_mcu2/                      # MCU2: STM32F103C8T6 (STM32CubeIDE)
│       └── mcu2_ble_fw/                 # Project STM32CubeIDE + openocd_clone.cfg
├── tests/                               # Unit test C99 thuần chạy trên PC
│   └── common/
│       ├── tb_ring_buffer.c
│       └── tb_protocol.c
├── scripts/                             # Script tự động hóa đa nền tảng
│   └── run_tb.py                        # Build & chạy unit test trên Linux / CMD / PowerShell / Git Bash
└── pc_console/                          # Công cụ Serial Console / Python mở rộng (Giai đoạn 2)
```

---

## 3. Chạy Unit Test thư viện `common/` trên PC

Yêu cầu: Python 3 và trình biên dịch C (`gcc` / `cc` / `clang`) trong `PATH`. Chạy giống nhau trên **CMD, PowerShell, Git Bash, Linux**:

```bash
python scripts/run_tb.py                # Build & chạy toàn bộ unit test (ring_buffer + protocol)
python scripts/run_tb.py ring_buffer    # Chạy riêng ring_buffer
python scripts/run_tb.py protocol       # Chạy riêng protocol (CRC-8 + Encode + Parser)
python scripts/run_tb.py --clean        # Xóa thư mục build/
```

---

## 4. Tiến độ & Lộ trình thực hiện

### Giai đoạn 1 — Thông luồng cốt lõi
- [x] **Test 1 (BLE độc lập):** iPhone LightBlue phát `SV:23207064:BuiGiaHuy` → ESP32-S Active Scan bắt chuẩn chuỗi.
- [x] **Test 2 (STM32 → PC):** Tạo project STM32CubeIDE (`USART1` HAL, `USART2` LL + NVIC, Clock 72MHz, `PC13`), nạp chip clone bằng OpenOCD CLI, LED nháy & `COM18` in `STM32 Ready`.
- [x] **Thư viện `common/ring_buffer`:** Cài đặt 6 API lock-free SPSC + Unit Test `tb_ring_buffer.c` **PASS**.
- [x] **Thư viện `common/protocol`:** Cài đặt CRC-8 (`0x07`) + `proto_encode` + State Machine 8 trạng thái + Unit Test `tb_protocol.c` (6 kịch bản) **PASS**.
- [ ] **Tích hợp MCU2 (STM32F103):** Nhúng `common/` vào STM32CubeIDE, cài `USART2_IRQHandler` (`RXNE`/`TXE`) + giải mã frame → in lên `USART1` (PC Console) & trả `ACK`/`NACK`.
- [ ] **Tích hợp MCU1 (ESP32-S):** Scan BLE lọc `SV:` → tách `ID:Name` → đóng gói frame gửi `Serial2` → nhận & in `ACK`/`NACK` từ STM32.
- [ ] **Ghép & kiểm thử toàn hệ thống:** `iPhone → ESP32 ↔ STM32 → CH340 → PC Console`.

### Giai đoạn 2 — Mở rộng (sau khi thông luồng)
- [ ] Gửi kèm `RSSI` hoặc giá trị cảm biến nội STM32 qua `PROTO_MSG_SENSOR_DATA`.
- [ ] Gửi lệnh điều khiển từ PC Console (`START/STOP scan`, `PING`) qua `PROTO_MSG_CMD_CONTROL`.
- [ ] Viết công cụ Python Console hiển thị bảng & lưu log CSV tại `pc_console/`.
