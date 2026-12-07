# Unit Test C thuần trên PC (`tests/`)

Chứa các testbench C99 thuần kiểm thử thư viện `common/` ngay trên PC trước khi nạp xuống STM32 và ESP32.

## Danh sách testbench hiện có
- `tests/common/tb_ring_buffer.c`: Kiểm thử `rb_init`, `rb_is_empty`, `rb_is_full`, `rb_push`, `rb_pop`, `rb_available`, tham số `NULL`, FIFO, tràn buffer (overflow) và quay vòng (`head < tail`).
- `tests/common/tb_protocol.c`: Kiểm thử `crc8_compute` (3 vector chuẩn) và 5 kịch bản `protocol` (Encode→Decode, byte rác & bẫy `0xAA 0xAA 0x55`, payload `len == 0`, lỗi 1 bit CRC, 2 frame nối đuôi nhau).

## Cách chạy (Windows CMD / PowerShell / Git Bash / Linux)
```bash
python scripts/run_tb.py                # Chạy tất cả
python scripts/run_tb.py ring_buffer    # Chạy riêng ring_buffer
python scripts/run_tb.py protocol       # Chạy riêng protocol
python scripts/run_tb.py --clean        # Dọn thư mục build/
```
*(Xem chi tiết phương pháp viết script tại `docs/cross_platform_scripting_guide.md`).*
