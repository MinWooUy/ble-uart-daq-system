# Unit Test C thuần trên PC (`tests/`)

Vì `common/ring_buffer/` và `common/protocol/` được viết bằng **C thuần**, bạn có thể biên dịch và kiểm thử ngay trên máy tính (bằng `gcc` / MinGW) **trước khi nạp xuống STM32/ESP32**.

## Các kịch bản nên viết test
1. **Ring Buffer:**
   - Push/Pop bình thường, kiểm tra trạng thái rỗng / đầy.
   - Đẩy quá sức chứa (wrap-around quay vòng chỉ số `head`/`tail` và xử lý overflow).
2. **Protocol & CRC-8:**
   - Encode một frame `MSG_STUDENT_DATA`, sau đó đưa từng byte vào Parser → kiểm tra giải mã đúng `SEQ`, `TYPE`, `ID`, `Name`.
   - Chèn byte rác trước `SOF1/SOF2` → Parser vẫn tự đồng bộ và bắt đúng frame.
   - Cố tình làm sai 1 bit dữ liệu → Parser phải phát hiện lỗi CRC và từ chối gói tin.
   - Truyền 2 frame dính liền nhau không có khoảng nghỉ → Parser tách được cả 2 frame.
