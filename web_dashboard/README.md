# Web Dashboard — Thành viên 3

Giao diện HTML/CSS/JS nhận dữ liệu từ MQTT qua WebSocket. Các topic và JSON bám theo `docs/mqtt_api_spec.md`.

## Chạy thử

1. Từ thư mục gốc của repository, cài thư viện Python: `python3 -m pip install --user -r pc_console/requirements.txt` (hoặc dùng môi trường ảo).
2. Terminal 1: `python3 pc_console/mock_esp32_pub.py` — phát dữ liệu cảm biến/sinh viên giả và phản hồi cấu hình.
3. Terminal 2: `cd web_dashboard && python3 -m http.server 8000`.
4. Mở `http://localhost:8000`, nhấn **Kết nối**. Web dùng `ws://broker.emqx.io:8083/mqtt` theo hợp đồng nhóm. Nếu dùng HTTPS, web chọn `wss://broker.emqx.io:8084/mqtt`.
5. Thử **Áp dụng cấu hình** và kiểm tra ACK. Có thể chỉnh URL broker nếu nhóm dùng broker khác.

Cần internet để tải `mqtt.js`, `Chart.js` từ CDN và kết nối broker công khai. Topic công khai `khtn/daq_giahuy` có thể nhận dữ liệu từ người khác; dùng broker/topic riêng khi demo quan trọng.

## Lưu lịch sử

`python3 pc_console/mqtt_db_logger.py listen` — lưu vào `pc_console/daq_history.db`.

`python3 pc_console/mqtt_db_logger.py export sensor sensor.csv` hoặc `python3 pc_console/mqtt_db_logger.py export student students.csv` — xuất CSV.

Các lệnh hỗ trợ `--host`, `--port`, `--prefix` để dùng broker/topic khác; logger hỗ trợ `--db` trước lệnh `listen`/`export`.
