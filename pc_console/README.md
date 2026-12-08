# MQTT Logger và Mock ESP32

Hai script này dùng cho phần Web Dashboard trong Giai đoạn 2. Cài `paho-mqtt` trong môi trường ảo:

```bash
python3 -m venv .venv
.venv/bin/python -m pip install -r pc_console/requirements.txt
```

Chạy từ thư mục gốc repository:

```bash
.venv/bin/python pc_console/mock_esp32_pub.py
.venv/bin/python pc_console/mqtt_db_logger.py listen
.venv/bin/python pc_console/mqtt_db_logger.py export sensor sensor.csv
.venv/bin/python pc_console/mqtt_db_logger.py export student students.csv
```

Mock phát JSON cảm biến mỗi giây, phát sinh viên mỗi 5 mẫu và trả `config/ack` khi Web gửi `config/set`. Logger lưu `sensor` và `student` vào `pc_console/daq_history.db` bằng SQLite.

Mặc định dùng broker `broker.emqx.io:1883` và prefix `khtn/daq_giahuy` theo `docs/mqtt_api_spec.md`. Có thể đổi với `--host`, `--port`, `--prefix`; logger đổi file bằng `--db` (đặt trước `listen`/`export`). Dừng bằng Ctrl+C.
