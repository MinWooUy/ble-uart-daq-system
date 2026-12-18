# Kiến trúc hệ thống (Block Diagram)

> Tài liệu dành cho **cả người đọc và AI agent**. Mọi sơ đồ viết bằng Mermaid (text) nên agent đọc trực tiếp được; GitHub / VS Code (Markdown Preview Mermaid) render thành hình cho người xem. Bản `.mmd` + `.svg` của từng sơ đồ nằm trong [`docs/diagrams/`](diagrams/).
>
> Nguồn sự thật: mã nguồn. Khi sửa code làm đổi luồng dữ liệu, cập nhật lại sơ đồ tương ứng.

## Mục lục

1. [Sơ đồ khối phần cứng](#1-sơ-đồ-khối-phần-cứng)
2. [Sơ đồ khối phần mềm firmware](#2-sơ-đồ-khối-phần-mềm-firmware)
3. [Luồng gói tin ESP32 ↔ STM32 (sequence)](#3-luồng-gói-tin-esp32--stm32-sequence)
4. [State machine bộ giải mã frame](#4-state-machine-bộ-giải-mã-frame)
5. [Bản đồ module & test](#5-bản-đồ-module--test)
6. [Chỉ mục thành phần (cho agent)](#6-chỉ-mục-thành-phần-cho-agent)

---

## 1. Sơ đồ khối phần cứng

Dữ liệu đi từ iPhone qua BLE tới ESP32, sang STM32 bằng UART có protocol riêng, rồi lên PC qua CH340. Mọi tín hiệu logic 3.3V, chung GND.

```mermaid
flowchart LR
    PHONE["📱 iPhone - LightBlue<br/>BLE Advertising<br/>Local Name = SV:MSSV:Ten"]

    subgraph MCU1["⚙️ MCU1: ESP32-S - Arduino IDE"]
        direction TB
        BLE["📡 BLE Active Scan"]
        E_U2["🔌 Serial2 - UART2<br/>GPIO17 TX / GPIO16 RX"]
        E_U0["🔌 Serial - UART0 USB"]
    end

    subgraph MCU2["⚙️ MCU2: STM32F103C8T6 - STM32CubeIDE, 72 MHz"]
        direction TB
        S_U2["🔌 USART2 - LL + IRQ<br/>PA3 RX / PA2 TX"]
        S_U1["🔌 USART1 - HAL<br/>PA9 TX / PA10 RX"]
        LED["💡 LED PC13"]
        SWD["🔧 SWD PA13 / PA14"]
    end

    CH340["🔌 USB-TTL CH340<br/>jumper 3.3V"]
    PCCON["🖥️ PC Console<br/>Tera Term / PuTTY"]
    SERMON["🖥️ Arduino Serial Monitor"]
    STLINK["🔧 ST-Link V2<br/>OpenOCD"]

    PHONE -- "BLE adv + scan response" --> BLE
    BLE -- "proto_encode" --> E_U2
    E_U2 -- "STUDENT_DATA frame<br/>115200 8N1" --> S_U2
    S_U2 -- "ACK / NACK frame" --> E_U2
    S_U1 -- "log text" --> CH340
    CH340 -- "USB COM" --> PCCON
    E_U0 -- "debug log" --> SERMON
    STLINK -- "nạp / debug" --> SWD

    classDef phone fill:#FFE4B5,stroke:#333,stroke-width:2px,color:black
    classDef periph fill:#87CEEB,stroke:#333,stroke-width:2px,color:darkblue
    classDef host fill:#90EE90,stroke:#333,stroke-width:2px,color:darkgreen
    classDef tool fill:#E6E6FA,stroke:#333,stroke-width:2px,color:darkblue

    class PHONE phone
    class BLE,E_U2,E_U0,S_U2,S_U1,LED,SWD periph
    class PCCON,SERMON host
    class CH340,STLINK tool
```

| Liên kết | Chân | Thông số |
|---|---|---|
| ESP32 → STM32 | `GPIO17` (TX2) → `PA3` (USART2_RX) | `115200 8N1`, 3.3V |
| STM32 → ESP32 | `PA2` (USART2_TX) → `GPIO16` (RX2) | `115200 8N1`, 3.3V |
| STM32 → PC | `PA9` (USART1_TX) → `RXD` CH340 | `115200 8N1` |
| ST-Link → STM32 | `SWDIO` → `PA13`, `SWCLK` → `PA14` | OpenOCD, `openocd_clone.cfg` |

Chi tiết nối dây: [`hardware_wiring.md`](hardware_wiring.md).

---

## 2. Sơ đồ khối phần mềm firmware

ESP32 xử lý BLE trong callback, gửi frame bằng `Serial2`. STM32 nhận byte trong ISR vào ring buffer, `main()` loop giải mã và phản hồi. Thư viện `common/` (C99 thuần) dùng chung cho cả hai MCU và unit test.

```mermaid
flowchart TB
    subgraph ESP["⚙️ MCU1: esp32_ble_gateway.ino"]
        direction TB
        CB["📡 MyAdvertisedDeviceCallbacks::onResult<br/>lọc tên bắt đầu SV:<br/>chống gửi trùng SEND_INTERVAL_MS = 2000"]
        SSF["📤 send_student_frame<br/>seq = ++tx_seq, type = STUDENT_DATA"]
        ELOOP["🔄 loop: pBLEScan->start 1 s<br/>rồi process_stm32_rx"]
        PRX["📥 process_stm32_rx<br/>in ACK_SEQ / NACK CODE ra Serial"]
        CB --> SSF
        ELOOP --> PRX
    end

    subgraph STM["⚙️ MCU2: mcu2_ble_fw"]
        direction TB
        IRQ["⚡ USART2_IRQHandler<br/>gọi uart2_irq_handler"]
        RXRB[("💾 rx_rb 128 B")]
        TXRB[("💾 tx_rb 128 B")]
        DRV["🔌 uart2_driver<br/>uart2_read_byte / uart2_send_bytes"]
        MLOOP["🔄 main loop<br/>rút byte, feed parser"]
        DISPATCH{"✓ kết quả parse"}
        ACK["📤 send_ack seq"]
        NACK["📤 send_nack seq, err_code"]
        LOG["📝 pc_console_print<br/>HAL_UART_Transmit USART1"]
        TICK["💡 mỗi 2000 ms toggle PC13<br/>ENABLE_LOOPBACK_TEST = 0"]

        IRQ -- "RXNE: rb_push" --> RXRB
        TXRB -- "TXE: rb_pop, rỗng thì tắt TXE" --> IRQ
        RXRB --> DRV
        DRV --> TXRB
        DRV --> MLOOP
        MLOOP --> DISPATCH
        DISPATCH -- "OK + STUDENT_DATA" --> LOG
        DISPATCH -- "OK + STUDENT_DATA" --> ACK
        DISPATCH -- "ERR_LEN / ERR_CRC / ERR_EOF" --> NACK
        DISPATCH -- "ERR_*" --> LOG
        ACK --> DRV
        NACK --> DRV
        MLOOP --> TICK
    end

    subgraph COMMON["📦 common/ - C99, extern C"]
        direction LR
        PROTO["protocol<br/>proto_encode<br/>proto_parser_init / proto_parser_feed"]
        CRC["crc8<br/>crc8_compute, poly 0x07"]
        RB["ring_buffer<br/>SPSC lock-free<br/>rb_push / rb_pop / rb_available"]
        PROTO --> CRC
    end

    SSF -. "dùng" .-> PROTO
    PRX -. "dùng" .-> PROTO
    MLOOP -. "dùng" .-> PROTO
    ACK -. "dùng" .-> PROTO
    DRV -. "dùng" .-> RB

    SSF == "UART2 frame" ==> IRQ
    IRQ == "UART2 ACK / NACK" ==> PRX

    classDef isr fill:#FFB6C1,stroke:#DC143C,stroke-width:2px,color:black
    classDef logic fill:#87CEEB,stroke:#333,stroke-width:2px,color:darkblue
    classDef buf fill:#E6E6FA,stroke:#333,stroke-width:2px,color:darkblue
    classDef lib fill:#90EE90,stroke:#333,stroke-width:2px,color:darkgreen
    classDef decision fill:#FFD700,stroke:#333,stroke-width:2px,color:black

    class IRQ isr
    class CB,SSF,ELOOP,PRX,DRV,MLOOP,ACK,NACK,LOG,TICK logic
    class RXRB,TXRB buf
    class PROTO,CRC,RB lib
    class DISPATCH decision
```

**Ranh giới ngắt / main** (STM32): chỉ `uart2_irq_handler` chạy trong ngữ cảnh ngắt. Ring buffer là SPSC: `rx_rb` do ISR ghi, main đọc; `tx_rb` do main ghi, ISR đọc. Thiết kế chi tiết: [`ring_buffer_and_isr_design.md`](ring_buffer_and_isr_design.md).

---

## 3. Luồng gói tin ESP32 ↔ STM32 (sequence)

```mermaid
sequenceDiagram
    autonumber
    participant PH as 📱 iPhone LightBlue
    participant E as ⚙️ ESP32 MCU1
    participant S as ⚙️ STM32 MCU2
    participant PC as 🖥️ PC Console

    PH-)E: BLE adv, Local Name SV:23207064:BuiGiaHuy
    Note over E: onResult: tên bắt đầu SV:<br/>và đã qua 2000 ms từ lần gửi trước
    E->>E: payload = tên bỏ 3 ký tự đầu<br/>proto_encode seq=N, type=0x01
    E->>S: AA 55 N 01 LEN payload CRC8 5A
    Note over S: ISR RXNE đẩy từng byte vào rx_rb<br/>main loop feed proto_parser_feed

    alt PROTO_PARSE_OK, type STUDENT_DATA
        S->>PC: [STUDENT] SEQ=N | DATA=23207064:BuiGiaHuy
        S->>E: ACK frame, type=0x06, payload ack_seq=N
        E->>E: Serial: [ESP32 RX] STM32 ACK | ACK_SEQ=N
    else PROTO_PARSE_ERR_LEN / ERR_CRC / ERR_EOF
        S->>PC: [PARSE ERR] code=2|3|4
        S->>E: NACK frame, type=0x15, payload seq, err_code
        E->>E: Serial: [ESP32 RX] STM32 NACK | ERR_SEQ CODE
    end
```

Khung truyền (chi tiết: [`protocol_spec.md`](protocol_spec.md)):

| Byte | 0 | 1 | 2 | 3 | 4 | 5 .. 4+LEN | 5+LEN | 6+LEN |
|---|---|---|---|---|---|---|---|---|
| Trường | `0xAA` | `0x55` | SEQ | TYPE | LEN (≤ 64) | PAYLOAD | CRC8 | `0x5A` |

CRC-8 (`0x07`) tính trên SEQ + TYPE + LEN + PAYLOAD (`3 + LEN` byte). Overhead 7 byte, frame tối đa 71 byte.

| TYPE | Giá trị | Trạng thái |
|---|---|---|
| `PROTO_MSG_STUDENT_DATA` | `0x01` | Đang dùng |
| `PROTO_MSG_SENSOR_DATA` | `0x02` | Giai đoạn 2 |
| `PROTO_MSG_CMD_CONTROL` | `0x03` | Giai đoạn 2 |
| `PROTO_MSG_ACK` | `0x06` | Đang dùng |
| `PROTO_MSG_NACK` | `0x15` | Đang dùng |

---

## 4. State machine bộ giải mã frame

`proto_parser_feed()` trong `common/protocol/protocol.c`, mỗi lần nhận 1 byte. Trả về `PROTO_PARSE_INCOMPLETE` cho mọi byte trừ khi ghi chú khác.

```mermaid
stateDiagram-v2
    [*] --> WAIT_SOF1
    WAIT_SOF1 --> WAIT_SOF1: byte khác 0xAA
    WAIT_SOF1 --> WAIT_SOF2: 0xAA
    WAIT_SOF2 --> READ_SEQ: 0x55
    WAIT_SOF2 --> WAIT_SOF2: 0xAA lặp lại
    WAIT_SOF2 --> WAIT_SOF1: byte khác
    READ_SEQ --> READ_TYPE: lưu seq
    READ_TYPE --> READ_LEN: lưu type
    READ_LEN --> WAIT_SOF1: LEN lớn hơn 64, trả ERR_LEN
    READ_LEN --> READ_CRC: LEN = 0
    READ_LEN --> READ_PAYLOAD: LEN từ 1 đến 64
    READ_PAYLOAD --> READ_PAYLOAD: còn thiếu byte
    READ_PAYLOAD --> READ_CRC: đủ LEN byte
    READ_CRC --> READ_EOF: lưu rx_crc
    READ_EOF --> WAIT_SOF1: khác 0x5A, trả ERR_EOF
    READ_EOF --> WAIT_SOF1: CRC sai, trả ERR_CRC
    READ_EOF --> WAIT_SOF1: CRC đúng, trả OK + out_frame
```

---

## 5. Bản đồ module & test

```mermaid
flowchart LR
    subgraph LIB["📦 common/"]
        RBH["ring_buffer/ring_buffer.c"]
        PRH["protocol/protocol.c"]
        CRH["protocol/crc8.c"]
        PRH --> CRH
    end

    subgraph FW1["⚙️ firmware/esp32_mcu1/esp32_ble_gateway/"]
        INO["esp32_ble_gateway.ino"]
        SRC["src/common/ - bản copy hoặc junction"]
        INO --> SRC
    end

    subgraph FW2["⚙️ firmware/stm32_mcu2/mcu2_ble_fw/Core/"]
        MAIN["Src/main.c"]
        IT["Src/stm32f1xx_it.c"]
        U2["Src/uart2_driver.c"]
        MAIN --> U2
        IT --> U2
    end

    subgraph TST["✅ tests/common/"]
        TBR["tb_ring_buffer.c"]
        TBP["tb_protocol.c"]
    end

    RUN["🐍 scripts/run_tb.py<br/>gcc / cc / clang"]
    PCC["🖥️ pc_console/ - Giai đoạn 2"]

    SRC -. "copy của" .-> PRH
    MAIN --> PRH
    U2 --> RBH
    TBR --> RBH
    TBP --> PRH
    RUN -- "build + run" --> TBR
    RUN -- "build + run" --> TBP

    classDef lib fill:#90EE90,stroke:#333,stroke-width:2px,color:darkgreen
    classDef fw fill:#87CEEB,stroke:#333,stroke-width:2px,color:darkblue
    classDef test fill:#FFE4B5,stroke:#333,stroke-width:2px,color:black
    classDef todo fill:#D3D3D3,stroke:#666,stroke-width:2px,stroke-dasharray:5 5,color:black

    class RBH,PRH,CRH lib
    class INO,SRC,MAIN,IT,U2 fw
    class TBR,TBP,RUN test
    class PCC todo
```

---

## 6. Chỉ mục thành phần (cho agent)

| Thành phần | File | API / điểm vào chính | Chạy ở |
|---|---|---|---|
| Ring buffer SPSC | `common/ring_buffer/ring_buffer.{h,c}` | `rb_init`, `rb_push`, `rb_pop`, `rb_available`, `rb_is_empty`, `rb_is_full` | STM32, PC test |
| CRC-8 | `common/protocol/crc8.{h,c}` | `crc8_compute` (poly `0x07`) | ESP32, STM32, PC test |
| Protocol | `common/protocol/protocol.{h,c}` | `proto_encode`, `proto_parser_init`, `proto_parser_feed`, `proto_pack_*` / `proto_unpack_*` (SENSOR_DATA, SENSOR_CONFIG) | ESP32, STM32, PC test |
| Lưu cấu hình Flash | `common/storage/flash_storage.{h,c}` | `flash_storage_init`, `flash_storage_load`, `flash_storage_save`; nền tảng cấp hàm qua `flash_storage_if_t` | STM32, PC test |
| Tính toán cảm biến | `common/sensor/sensor_calc.{h,c}` | `sensor_ntc_adc_to_c_x100`, `sensor_ldr_adc_to_pct_x10`, `sensor_calibrate`, `sensor_ema`, `sensor_dht11_decode`, `sensor_alarm_flags` | STM32, PC test |
| Driver cảm biến | `firmware/stm32_mcu2/mcu2_ble_fw/Core/Src/sensor_driver.c` | `sensor_driver_init`, `sensor_task` (ADC1 `PA0`/`PA1`, DHT11 `PB0` + TIM2) | STM32 |
| BLE gateway | `firmware/esp32_mcu1/esp32_ble_gateway/esp32_ble_gateway.ino` | `setup`, `loop`, `MyAdvertisedDeviceCallbacks::onResult`, `send_student_frame`, `process_stm32_rx` | ESP32 |
| UART2 driver | `firmware/stm32_mcu2/mcu2_ble_fw/Core/Src/uart2_driver.c` | `uart2_driver_init`, `uart2_irq_handler`, `uart2_read_byte`, `uart2_send_bytes` | STM32 |
| ISR vector | `firmware/stm32_mcu2/mcu2_ble_fw/Core/Src/stm32f1xx_it.c` | `USART2_IRQHandler` gọi `uart2_irq_handler` | STM32 |
| Ứng dụng MCU2 | `firmware/stm32_mcu2/mcu2_ble_fw/Core/Src/main.c` | `main`, `pc_console_print`, `send_ack`, `send_nack`, cờ `ENABLE_LOOPBACK_TEST` | STM32 |
| Unit test | `tests/common/tb_ring_buffer.c`, `tests/common/tb_protocol.c` | `python scripts/run_tb.py [ring_buffer\|protocol\|--clean]` | PC |

Hằng số quan trọng: `PROTO_MAX_PAYLOAD = 64`, `PROTO_OVERHEAD = 7`, `RX_STORAGE_LEN = TX_STORAGE_LEN = 128`, `SEND_INTERVAL_MS = 2000`, UART `115200 8N1`.
