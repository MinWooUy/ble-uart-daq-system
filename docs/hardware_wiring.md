# Sơ đồ nối dây & Cấu hình phần cứng

> **An toàn điện áp:** Cả ESP32 và STM32F103C8T6 đều hoạt động ở mức logic **3.3V**.
> - Nếu mạch **USB-TTL CH340** có jumper chọn `3.3V / 5V`, hãy gạt sang **3.3V**.
> - **Bắt buộc nối chung GND** giữa ESP32, STM32 và CH340.

---

## 1. Kết nối MCU1 (ESP32) ↔ MCU2 (STM32F103C8T6) — UART2

| ESP32 (UART2) | Hướng | STM32F103C8T6 (USART2) | Ghi chú |
| :--- | :---: | :--- | :--- |
| `GPIO17` (TX2) | `──►` | `PA3` (USART2_RX) | Chiều gửi dữ liệu BLE |
| `GPIO16` (RX2) | `◄──` | `PA2` (USART2_TX) | Chiều phản hồi ACK/NACK & lệnh |
| `GND` | `───` | `GND` | Chung mass |

*Thông số UART đề xuất:* `115200 bps`, `8 data bits`, `No parity`, `1 stop bit` (`115200 8N1`).

---

## 2. Kết nối MCU2 (STM32F103C8T6) ↔ PC Console (qua CH340) — UART1

| STM32F103C8T6 (USART1) | Hướng | USB-TTL CH340 | Ghi chú |
| :--- | :---: | :--- | :--- |
| `PA9` (USART1_TX) | `──►` | `RXD` | In thông tin đã giải mã lên PC |
| `PA10` (USART1_RX) | `◄──` | `TXD` | (Mở rộng) Nhận lệnh từ PC Console |
| `GND` | `───` | `GND` | Chung mass |

*Lưu ý:* Không cần nối dây `VCC` giữa CH340 và STM32 nếu STM32 đã được cấp nguồn từ ST-Link hoặc cổng USB riêng (tránh xung đột nguồn).

---

## 3. Kết nối nạp & debug STM32 (ST-Link V2)

| ST-Link V2 | STM32F103C8T6 (Blue Pill) |
| :--- | :--- |
| `SWDIO` | `PA13` (`SWDIO`) |
| `SWCLK` | `PA14` (`SWCLK`) |
| `GND` | `GND` |
| `3.3V` | `3.3V` *(chỉ cấp 1 nguồn duy nhất)* |

---

## 4. Nguồn phát BLE trên iPhone (LightBlue)

1. Mở app **LightBlue** → tab **Virtual Devices** → nhấn `+` tạo thiết bị ảo mới.
2. Vào **Advertising Data** → đặt **Local Name** theo định dạng gọn (≤ 20 ký tự):
   ```text
   SV:<MSSV>:<Ten>
   ```
   Ví dụ: `SV:23207064:BuiGiaHuy`
3. Bật phát quảng bá và **giữ màn hình điện thoại sáng (app ở foreground)** trong lúc test.
4. Bên ESP32 nhớ bật **Active Scan** (`setActiveScan(true)`) để nhận được `Local Name` trong gói *Scan Response* của iOS.

---

## 5. Kết nối cảm biến trên STM32F103C8T6 (Giai đoạn 2)

| Cảm biến | Chân STM32F103C8T6 | Ngoại vi | Ghi chú đấu nối phần cứng |
| :--- | :---: | :---: | :--- |
| **Nhiệt độ NTC (10kΩ)** | `PA0` | `ADC1_IN0` | Mắc cầu phân áp `3.3V ─ R_10k ─ PA0 ─ NTC ─ GND` *(hoặc dùng module có chân AO ra 3.3V)* |
| **Quang trở LDR** | `PA1` | `ADC1_IN1` | Mắc cầu phân áp `3.3V ─ LDR ─ PA1 ─ R_10k ─ GND` *(hoặc dùng module có chân AO ra 3.3V)* |
| **DHT11 (Nhiệt – Ẩm)** | `PB0` | `GPIO + TIM2 (1µs)` | Cấp nguồn `3.3V` + `GND`; nếu dùng DHT11 4 chân rời cần thêm điện trở kéo lên `4.7kΩ..10kΩ` từ `DATA` lên `3.3V` |

> **An toàn ADC STM32F103:** Điện áp đưa vào chân `PA0`, `PA1` tuyệt đối **không vượt quá `3.3V`** (không lấy nguồn `5V` cho cầu phân áp cảm biến).
