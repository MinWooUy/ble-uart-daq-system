# BLE–UART Data Acquisition System

Đồ án môn học **Thu nhận dữ liệu và Giao tiếp máy tính**.

## 1. Kiến trúc hệ thống

```text
[iPhone: LightBlue]
       │  BLE Advertising (Local Name: "SV:<MSSV>:<Name>")
       ▼
[MCU1: ESP32]  ──(Arduino IDE, BLE Active Scan)
       │ ▲
       │ │  UART 2 chiều (3.3V, 115200 8N1) + Protocol tự định nghĩa (CRC + ACK/NACK)
       ▼ │
[MCU2: STM32F103C8T6]  ──(STM32CubeIDE, Ring Buffer + Ngắt RX/TX)
       │  UART (USART1) qua USB-TTL CH340
       ▼
[PC Console]  ──(Hiển thị thông tin sinh viên & trạng thái gói tin)
```

## 2. Cấu trúc thư mục

```text
ble-uart-daq-system/
├── docs/                        # Tài liệu thiết kế giao thức & sơ đồ nối dây
│   ├── hardware_wiring.md       # Quy ước chân kết nối ESP32 <-> STM32 <-> CH340
│   ├── protocol_spec.md         # Đặc tả khung truyền (Frame, MSG_TYPE, CRC, ACK/NACK)
│   ├── stm32_clone_flashing_guide.md  # Hướng dẫn chẩn đoán & nạp chip STM32 clone bằng OpenOCD
│   └── cross_platform_scripting_guide.md # Phương pháp viết script build/test đa nền tảng bằng Python
├── scripts/                     # Script tự động hóa (build & chạy test đa nền tảng)
│   └── run_tb.py                # Chạy unit test C trên Linux / CMD / PowerShell / Git Bash
├── common/                      # Thư viện C thuần (C99) dùng chung cho cả 2 MCU
│   ├── ring_buffer/             # Vùng đệm vòng (Ring Buffer)
│   └── protocol/                # Đóng gói (Encode), giải mã State Machine (Decode), CRC-8
├── firmware/
│   ├── esp32_mcu1/              # Firmware ESP32 (Arduino IDE)
│   │   └── esp32_ble_gateway/   # Đặt file esp32_ble_gateway.ino tại đây
│   └── stm32_mcu2/              # Firmware STM32F103C8T6 (STM32CubeIDE)
├── pc_console/                  # Công cụ hiển thị / giả lập giao tiếp UART trên PC
└── tests/                       # Unit test C thuần trên PC cho ring_buffer & protocol
```

## 3. Lộ trình thực hiện (Giai đoạn 1 — Thông luồng)

1. **Test BLE độc lập:** Cài app **LightBlue** trên iPhone (Virtual Device, `Local Name` = `SV:<MSSV>:<Name>`), nạp sketch scan mẫu vào ESP32 (nhớ bật **Active Scan**) để kiểm chứng bắt đúng chuỗi.
2. **Viết & test C thuần trên PC (`common/` + `tests/`):**
   - Cài đặt `ring_buffer` (init, push, pop, full/empty, overflow handling).
   - Cài đặt `protocol` (encode frame, decode từng byte bằng State Machine, CRC-8).
3. **STM32F103C8T6 (`firmware/stm32_mcu2/`):**
   - Tạo project STM32CubeIDE, cấu hình `USART1` (PC qua CH340) và `USART2` (ESP32).
   - Cài đặt ngắt `RXNE` + `TXE` kết hợp `ring_buffer`.
   - Test bằng cách dùng CH340 gửi giả lập frame từ PC vào `USART2` xem STM32 giải mã và trả `ACK/NACK` đúng chưa.
4. **ESP32 (`firmware/esp32_mcu1/`):**
   - Scan BLE → lọc gói có tiền tố `SV:` → tách `ID Student` và `Name` → đóng gói frame gửi sang `UART2` → chờ nhận `ACK/NACK` từ STM32.
5. **Ghép toàn hệ thống & kiểm thử:** Nối `iPhone → ESP32 ↔ STM32 → CH340 → PC Console`, kiểm tra truyền liên tục, test lỗi CRC và chống lặp gói.
6. **Giai đoạn 2 (Mở rộng sau khi thông luồng):** Thêm `RSSI` / cảm biến nội STM32, lệnh điều khiển từ PC xuống ESP32 (`START/STOP scan`), hoặc app Python Console.
