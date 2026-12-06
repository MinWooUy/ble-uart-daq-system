# Phương pháp viết Automation Script đa nền tảng bằng Python

Tài liệu tổng quát hóa tư duy thiết kế và cú pháp cốt lõi để viết các script tự động hóa (build, chạy testbench, nạp firmware, dọn dẹp file tạm...) có thể **chạy giống hệt nhau trên Linux, macOS, Windows CMD, PowerShell và Git Bash** mà không cần cài thêm thư viện ngoài.

---

## 1. Vì sao chọn Python (thư viện chuẩn) thay vì `.bat`, `.ps1`, `.sh` hay `Makefile`?

| Công cụ | Điểm mạnh | Điểm yếu khi chạy đa nền tảng |
| :--- | :--- | :--- |
| **`.bat` (CMD)** | Có sẵn trên Windows | Không chạy trên Linux/macOS; cú pháp khó đọc, dễ lỗi với dấu cách. |
| **`.ps1` (PowerShell)** | Mạnh trên Windows | Hay bị chặn bởi `ExecutionPolicy`; ít phổ biến trên Linux. |
| **`.sh` (Bash)** | Chuẩn trên Linux/macOS/Git Bash | Không chạy trực tiếp trên CMD/PowerShell thuần của Windows. |
| **`Makefile`** | Rất chuẩn cho dự án C/C++ | Trên Windows CMD/PS hay thiếu `make`; các lệnh bên trong (`rm`, `mkdir -p`) vẫn lệ thuộc shell. |
| **Python 3 (stdlib)** | **1 file chạy chung mọi OS & mọi terminal**; cú pháp rõ ràng, xử lý đường dẫn/JSON/tham số mạnh | Chỉ cần máy có cài Python 3 (không cần `pip install`). |

> **Nguyên tắc chọn công cụ:** Nếu chỉ cần tự động hóa build/test/flash dùng chung cho nhóm hoặc nhiều hệ điều hành, **1 file Python dùng thư viện chuẩn (`pathlib`, `subprocess`, `shutil`, `argparse`, `os`, `sys`)** là phương án gọn, bền và dễ bảo trì nhất.

---

## 2. Sáu nguyên tắc vàng khi thiết kế Script

### Nguyên tắc 1: Tính đường dẫn theo vị trí file script (`__file__`), KHÔNG phụ thuộc thư mục đứng hiện tại (CWD)
Nếu viết đường dẫn cứng kiểu `"common/ring_buffer.c"`, script sẽ lỗi ngay nếu bạn đứng trong thư mục `scripts/` rồi gõ `python run_tb.py`.

* **Cách làm chuẩn:**
  ```python
  from pathlib import Path

  SCRIPTS_DIR = Path(__file__).resolve().parent  # Thư mục chứa file script hiện tại
  ROOT_DIR = SCRIPTS_DIR.parent                  # Thư mục gốc dự án
  BUILD_DIR = ROOT_DIR / "build"                 # Nối đường dẫn bằng toán tử /
  ```
* **Vì sao hiệu quả:** `pathlib.Path` tự chuyển dấu `/` thành `\` trên Windows và giữ `/` trên Linux/macOS. Dù người dùng đứng ở bất kỳ thư mục nào gọi script, đường dẫn vẫn luôn chính xác 100%.

---

### Nguyên tắc 2: Tách **Cấu hình (Data-driven)** khỏi **Logic xử lý**
Đừng viết lặp đi lặp lại các đoạn code biên dịch cho từng module. Hãy gom thông tin từng bài test / từng target vào một bảng cấu hình (`dict`):

```python
TESTS = {
    "ring_buffer": {
        "sources": ["common/ring_buffer/ring_buffer.c", "tests/common/tb_ring_buffer.c"],
        "includes": ["common/ring_buffer"],
    },
    # Mở rộng dự án: chỉ cần thêm 1 mục mới tại đây, không phải sửa hàm build!
    # "protocol": {
    #     "sources": ["common/protocol/protocol.c", "tests/common/tb_protocol.c"],
    #     "includes": ["common/protocol"],
    # },
}
```
* **Lợi ích:** Dễ đọc, dễ mở rộng cho các dự án lớn có hàng chục module, giảm thiểu sai sót do copy–paste.

---

### Nguyên tắc 3: Tự phát hiện công cụ & cho phép ghi đè bằng Biến môi trường (Environment Variable)
Mỗi máy tính có thể cài trình biên dịch khác nhau (`gcc`, `cc`, `clang`). Đừng hardcode cứng `"C:\Program Files\...\gcc.exe"` vào script chung!

```python
import os
import shutil
import sys

EXE_EXT = ".exe" if os.name == "nt" else ""  # "nt" là Windows, "posix" là Linux/macOS

def find_compiler() -> str:
    candidates = [os.environ.get("CC"), "gcc", "cc", "clang"]
    for c in candidates:
        if c and shutil.which(c):  # Kiểm tra lệnh c có tồn tại trong PATH không
            return c
    print("[ERROR] Không tìm thấy trình biên dịch C (gcc/cc/clang).")
    sys.exit(1)
```
* **Điểm linh động:**
  * Bình thường script tự tìm `gcc` trong `PATH`.
  * Khi muốn đổi compiler tạm thời mà không sửa code, chỉ cần truyền biến môi trường `CC` (VD trên Linux/Git Bash: `CC=clang python scripts/run_tb.py`).

---

### Nguyên tắc 4: Gọi lệnh ngoài bằng `subprocess.run(list)` — TUYỆT ĐỐI tránh `shell=True`
* **Sai (hay gãy khi đường dẫn có dấu cách hoặc đổi shell):**
  ```python
  os.system("gcc -I" + inc_path + " main.c -o build/app.exe")
  ```
* **Đúng (chuẩn an toàn & đa nền tảng):**
  ```python
  import subprocess

  cmd = [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", f"-I{inc_dir}", str(src), "-o", str(out_bin)]
  result = subprocess.run(cmd)
  if result.returncode != 0:
      return False
  ```
* **Vì sao:**
  1. Truyền từng tham số là một phần tử trong `list` → Python tự thoát ký tự đặc biệt và **không bị vỡ nếu tên thư mục chứa dấu cách** (như `C:\Users\Windows 10 Pro\...`).
  2. Không đi qua CMD hay Bash trung gian → chạy hoàn toàn giống nhau ở mọi terminal.
  3. Kiểm soát chính xác thành công/thất bại qua `result.returncode` (`0` = thành công, khác `0` = có lỗi).

---

### Nguyên tắc 5: Tạo giao diện dòng lệnh chuyên nghiệp với `argparse`
Thay vì đọc `sys.argv[1]` thủ công dễ lỗi, dùng `argparse` để tự động có cờ `-h / --help`, tham số tùy chọn và cờ bật/tắt:

```python
import argparse

parser = argparse.ArgumentParser(description="Build & run pure-C unit tests")
parser.add_argument("targets", nargs="*", help="Module cần chạy (bỏ trống = chạy hết)")
parser.add_argument("--clean", action="store_true", help="Xóa thư mục build")
args = parser.parse_args()
```
Nhờ đó người dùng (hoặc chính bạn sau vài tháng) chỉ cần gõ `python scripts/run_tb.py --help` là nhớ ngay cách dùng!

---

### Nguyên tắc 6: Trả về **Exit Code chuẩn** và tách riêng thư mục `build/`
* Luôn đặt điểm vào chuẩn ở cuối file:
  ```python
  if __name__ == "__main__":
      sys.exit(main())
  ```
* Hàm `main()` trả về **`0` khi mọi thứ PASS** và **`1` (hoặc số khác `0`) khi có bất kỳ bước nào FAIL**.
  * *Ý nghĩa thực tế:* Giúp chuỗi lệnh như `python scripts/run_tb.py && git push` hoặc hệ thống **CI/CD (GitHub Actions)** tự động dừng lại ngay nếu test fail!
* Mọi file sinh ra (`.exe`, `.o`, `.elf`, `.log`) phải dồn vào 1 thư mục riêng như `build/` (đã thêm vào `.gitignore`) để lệnh `--clean` dọn sạch trong 1 dòng (`shutil.rmtree(BUILD_DIR, ignore_errors=True)`).

---

## 3. Bảng tra cứu nhanh cú pháp Python hay dùng cho Script

| Cú pháp / Hàm | Ý nghĩa & Ví dụ thực tế |
| :--- | :--- |
| `f"tb_{name}{EXE_EXT}"` | **f-string**: chèn trực tiếp giá trị biến vào chuỗi. |
| `[*CFLAGS, "-O2"]` | **List unpacking (`*`)**: bung toàn bộ phần tử của list `CFLAGS` vào list mới. |
| `BUILD_DIR.mkdir(parents=True, exist_ok=True)` | Tạo thư mục (kể cả thư mục cha), **không báo lỗi** nếu thư mục đã tồn tại. |
| `shutil.rmtree(BUILD_DIR, ignore_errors=True)` | Xóa nguyên thư mục và toàn bộ file bên trong (tương đương `rm -rf`). |
| `dict.keys()` | Lấy danh sách toàn bộ tên khóa của dictionary (nhớ có chữ `s`: `keys()`). |
| `a if dieu_kien else b` | Toán tử 3 ngôi trong Python (tương đương `dieu_kien ? a : b` trong C). |
| `def ham(x: str) -> bool:` | Định nghĩa hàm có **type hint** (ghi chú kiểu tham số và kiểu trả về cho dễ đọc). |
| `if __name__ == "__main__":` | Chỉ chạy `main()` khi file được chạy trực tiếp; nếu file bị file khác `import` làm thư viện thì không tự chạy. |

---

## 4. Những lỗi cú pháp người code C hay gặp khi mới viết Python

1. **Quên dấu `:` cuối dòng `if`, `else`, `for`, `def`** *(C dùng `{ }`, Python dùng `:` và thụt lề)*.
2. **Trộn lẫn phím `Tab` và dấu cách `Space` khi thụt lề** → Python báo `TabError` (nên thống nhất **4 dấu cách** hoặc **1 Tab** xuyên suốt cả file).
3. **Thừa dấu `;` cuối dòng** *(Python không bắt buộc `;`, bỏ đi cho sạch)*.
4. **Nhầm `&&`, `||`, `!` của C** → trong Python phải viết bằng chữ: **`and`**, **`or`**, **`not`**.
5. **Nhầm `true` / `false`** → trong Python viết hoa chữ cái đầu: **`True`**, **`False`**, và rỗng là **`None`** (tương đương `NULL`).

---

## 5. Gợi ý mở rộng áp dụng cho các dự án khác

Cùng bộ khung 6 nguyên tắc này, bạn có thể áp dụng ngay cho rất nhiều tác vụ kỹ thuật khác:
* **`scripts/flash_stm32.py`:** Bọc lệnh nạp `openocd.exe` (tự nhận đường dẫn OpenOCD qua biến môi trường hoặc tự dò trong `C:\ST\...`, nhận cờ `--verify`, `--debug`).
* **Pipeline nhiều bước:** Chạy lần lượt `compile → unit test → static analysis (cppcheck)` và dừng ngay khi có bước trả về `returncode != 0`.
* **GitHub Actions CI:** Chỉ cần 1 dòng `run: python scripts/run_tb.py` trong file workflow `.github/workflows/ci.yml` là mỗi lần `git push`, GitHub tự động biên dịch và test code C của bạn trên máy chủ Linux!
