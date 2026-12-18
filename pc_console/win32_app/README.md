# DAQ Viewer (`pc_console/win32_app`)

App PC hiển thị dữ liệu cảm biến STM32. Viết bằng C thuần, dùng Win32 API + Common Controls, đồ thị tự vẽ bằng GDI, lưu bằng SQLite amalgamation.

## Chức năng
* **Tự nhận cảm biến:** STM32 gửi `SENSOR_DESC 0x05` (kênh, driver, chân, đại lượng, tên) và `SENSOR_DATA_V2 0x07` (giá trị theo ID), xem `docs/protocol_spec.md` mục Giai đoạn 3. App dựng bảng kênh từ DESC; kênh mới tự xuất hiện, không cần sửa App.
* **Đồ thị realtime:** nhiều đường, mỗi kênh một màu. Lăn chuột đổi độ rộng cửa sổ (10 giây – 1 giờ), rê chuột đọc giá trị.
* **Bảng kênh:** giá trị mới nhất, chân, driver, trạng thái. Ô tích dùng để ẩn/hiện đường. Nền đỏ khi vượt ngưỡng, nền cam khi cảm biến lỗi. Nhấp đúp để mở cấu hình kênh: tên, đơn vị, màu, hệ số `a·x + b`, ngưỡng dưới/trên.
* **RSSI + điểm danh BLE:** kênh `RSSI` (dBm) vẽ trên đồ thị như cảm biến, mặc định cảnh báo khi < −85 dBm. Bảng điểm danh bên phải: MSSV | Họ tên | RSSI | Thời gian (lần nhận gần nhất), giá trị lấy từ `STUDENT_DATA` của ESP32. Nút *Xóa điểm danh* xóa danh sách.
* **Lịch sử:** mọi mẫu lưu vào `daq_history.db` (đặt cạnh file `.exe`). Nút *Lịch sử...* chọn khoảng thời gian; kéo chuột để dời, lăn chuột để zoom, nhấp đúp để xem toàn bộ.
* **Xuất CSV:** xuất khoảng thời gian đang xem trên đồ thị (UTF-8 có BOM, mở bằng Excel).

## Nguồn dữ liệu
| Nguồn | Nối dây CH340 | Ghi chú |
| :--- | :--- | :--- |
| Giả lập | Không cần board | 4 cảm biến + RSSI, 3 sinh viên giả lập |
| COM - frame binary | `RXD` ← **PA2** (USART2 TX, cùng đường sang ESP32), `GND` chung | Đúng giao thức tự mô tả. Có kênh RSSI nhưng không có tên sinh viên, vì STUDENT_DATA đi trên PA3 |
| COM - text log | `RXD` ← **PA9** (USART1 TX), `GND` chung | Đọc dòng `[SENSOR] ...` và `[STUDENT] ... DATA=<MSSV>:<Name>:<RSSI>`: có cả RSSI lẫn bảng điểm danh |

Firmware cũ (chỉ gửi `SENSOR_DATA 0x02`) vẫn đọc được ở chế độ binary.

115200 8N1. Chỉ một chương trình được mở cổng COM tại một thời điểm, nên đóng Console của STM32CubeIDE trước.

## Build
Cần MinGW-w64 (`gcc`, `windres`, `mingw32-make`), ví dụ bản đi kèm Strawberry Perl:

```bat
set PATH=C:\Strawberry\c\bin;%PATH%
cd pc_console\win32_app
build.bat
build\daq_viewer.exe
```

File `.exe` link tĩnh, chạy được trên máy khác mà không cần DLL. Muốn build lại từ đầu thì xóa thư mục `build`.

## Cấu trúc
| File | Vai trò |
| :--- | :--- |
| `src/main.c` | Cửa sổ chính, bảng kênh, hộp thoại cấu hình kênh / lịch sử, xuất CSV |
| `src/chart.c` | Control đồ thị GDI (double-buffer, gộp điểm theo cột pixel) |
| `src/source.c` | Luồng đọc COM / giả lập, parser frame (`common/protocol`) và text log |
| `src/db.c` | SQLite: bảng `channels` (ánh xạ kênh), `samples` (ts, ch_id, value, status), `students` (điểm danh BLE) |
| `third_party/sqlite/` | SQLite 3.46.1 amalgamation |
