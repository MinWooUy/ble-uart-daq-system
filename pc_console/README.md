# PC Console & Công cụ kiểm thử (`pc_console/`)

- **Giai đoạn 1 (Thông luồng):** Dùng Serial Terminal có sẵn trên Windows (**Tera Term**, **PuTTY**, hoặc Serial Monitor) kết nối cổng COM của CH340 ở `115200 8N1` để xem dữ liệu STM32 in ra.
- **Giai đoạn 2 (Mở rộng):** Đặt script Python console (VD: `console_viewer.py`, `mock_mcu1_sender.py`) tại đây để hiển thị bảng trực quan, xuất log CSV hoặc giả lập frame gửi test STM32 trước khi ghép với ESP32.
