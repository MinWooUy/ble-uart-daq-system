# Web Dashboard (`web_dashboard/`) — Giai đoạn 2

Giao diện giám sát cảm biến thời gian thực và hiệu chỉnh tham số 2 chiều cho STM32 qua **MQTT over WebSocket** (HTML + CSS + JS thuần, chạy trên Safari iPhone, Android và Laptop).

## Cấu trúc dự kiến (Thành viên 3 phụ trách)
- `index.html`: Bố cục Live Cards (NTC, LDR, DHT11), Biểu đồ Real-time, Form Hiệu chỉnh tham số (có nút Lưu Flash STM32), Bảng Điểm danh BLE.
- `style.css`: Giao diện responsive cho cả điện thoại và laptop.
- `app.js`: Kết nối MQTT Broker qua `mqtt.js`, vẽ biểu đồ qua `Chart.js`, bám đúng hợp đồng JSON tại `docs/mqtt_api_spec.md`.

## Cách chạy nhanh
Mở trực tiếp `index.html` trên trình duyệt (hoặc chạy Live Server / `python -m http.server 8000` trong thư mục này).
