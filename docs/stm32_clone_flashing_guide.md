# Ghi chú kỹ thuật: Chẩn đoán & Nạp chip STM32F103 Clone trên STM32CubeIDE 1.17.0

Tài liệu tổng hợp quy trình tìm nguyên nhân và cách cấu hình nạp/debug ổn định cho board Blue Pill dùng chip clone (CKS32 / CS32 / GD32...) bằng ST-Link V2.

---

## 1. Dấu hiệu nhận biết & Quá trình khoanh vùng nguyên nhân

| Bước kiểm tra | Hiện tượng quan sát | Kết luận kỹ thuật |
| :--- | :--- | :--- |
| 1. Nạp bằng `ST-LINK GDB server` mặc định | Báo `Failed to start GDB server` / `Could not verify ST device!` | Trình nạp chính hãng của ST từ chối chip không phải ST. |
| 2. Đổi sang `ST-LINK (OpenOCD)` và đọc log Console | Thấy `SWD DPIDR 0x2ba01477` *(ST chính hãng là `0x1ba01477`)* | Xác nhận 100% chip trên board là **chip clone**. |
| 3. Nạp qua `STM32 C/C++ Application` (OpenOCD) nhưng LED `PC13` không nháy | Log dừng ở `undefined debug reason 8` → `shutdown command invoked`, **không có dòng `Verified OK`** | File `.elf` **chưa hề được nạp vào Flash**. Từ STM32CubeIDE 1.13+, chính plugin `STM32 C/C++ Application` vẫn chặn chip clone ngay cả khi dùng OpenOCD. |
| 4. Kiểm tra lại `main.c` (`MX_GPIO_Init`) | Lúc đầu `.ioc` bấm nhầm `PB13` thay vì `PC13` | Luôn kiểm tra `MX_GPIO_Init()` khi LED không nháy dù chip chạy vòng lặp. |

---

## 2. Cấu hình file `openocd_clone.cfg` (và lý do từng thiết lập)

File nằm tại: `firmware/stm32_mcu2/mcu2_ble_fw/openocd_clone.cfg`

```tcl
source [find interface/stlink-dap.cfg]
set CPUTAPID 0
...
transport select "dapdirect_swd"
...
set CLOCK_FREQ 1000
reset_config none
set CONNECT_UNDER_RESET 0
set CORE_RESET 1
...
source [find target/stm32f1x.cfg]

proc first_gdb_attach_hook {} {
    reset halt
}
```

**Vì sao phải chỉnh các thông số này?**
* **`set CPUTAPID 0`:** Tắt kiểm tra cứng ID `0x1ba01477` trong `stm32f1x.cfg`, cho phép OpenOCD chấp nhận ID `0x2ba01477` của chip clone.
* **`set CLOCK_FREQ 1000`:** Hạ xung SWD từ `8000/4000 kHz` xuống `1000 kHz` để truyền ổn định hơn với dây DuPont và chip clone.
* **`set CORE_RESET 1`:** Ép `stm32f1x.cfg` dùng kiểu reset **`vectreset`** thay vì `sysresetreq`, tránh lỗi `undefined debug reason 8` hay gặp trên lõi debug của chip clone.
* **`first_gdb_attach_hook { reset halt }`:** Dừng chip sạch sẽ trước khi GDB kết nối nạp/debug.
* **Giữ `interface/stlink-dap.cfg` (`dapdirect_swd`):** Vì script `st_scripts/target/stm32f1x.cfg` đi kèm STM32CubeIDE dùng lệnh `dap create`, bắt buộc đi với `stlink-dap.cfg` (không dùng `stlink.cfg` kiểu cũ).

---

## 3. Quy trình Build & Nạp hằng ngày (nhanh ~2 giây)

### Bước 1 — Build trong STM32CubeIDE
Code bình thường trên STM32CubeIDE → nhấn **`Ctrl + B`** để biên dịch ra file `Debug/mcu2_ble_fw.elf`.

### Bước 2 — Nạp thẳng bằng OpenOCD CLI (PowerShell)
Chạy từ thư mục `firmware/stm32_mcu2/mcu2_ble_fw`:

```powershell
& "C:\ST\STM32CubeIDE_1.17.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.openocd.win32_2.4.0.202409170845\tools\bin\openocd.exe" `
  -s "C:\ST\STM32CubeIDE_1.17.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.debug.openocd_2.3.0.202411041438\resources\openocd\st_scripts" `
  -f openocd_clone.cfg `
  -c "init" -c "halt" -c "flash write_image erase Debug/mcu2_ble_fw.elf" -c "verify_image Debug/mcu2_ble_fw.elf" -c "reset run" -c "exit"
```

* **Dấu hiệu nạp thành công:** Log hiện rõ **`wrote ... bytes`** và **`verified ... bytes`** *(dùng `init → halt` trực tiếp giúp tránh lỗi `timed out while waiting for target halted` của lệnh `program` trên chip clone)*.

### Bước 3 — (Tùy chọn) Khi cần Debug từng bước (Step Over / Breakpoint)
1. Mở 1 cửa sổ PowerShell chạy OpenOCD ở chế độ server (bỏ phần `-c "program ..."`):
   ```powershell
   & "C:\ST\STM32CubeIDE_1.17.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.openocd.win32_2.4.0.202409170845\tools\bin\openocd.exe" `
     -s "C:\ST\STM32CubeIDE_1.17.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.debug.openocd_2.3.0.202411041438\resources\openocd\st_scripts" `
     -f openocd_clone.cfg
   ```
2. Trong STM32CubeIDE → **`Run → Debug Configurations...`** → tạo cấu hình dưới mục **`GDB Hardware Debugging`** (không dùng `STM32 C/C++ Application`), trỏ tới `localhost:3333` để debug bằng GDB thuần.

---

## 4. Checklist kiểm tra nhanh nếu nạp xong mà mạch chưa chạy
- [ ] Trong `.ioc` đã bật **`SYS → Debug: Serial Wire`** chưa?
- [ ] Hai jumper **`BOOT0`** và **`BOOT1`** trên board đều đang ở vị trí **`0`**?
- [ ] Chân LED đúng là **`PC13`** (không bị nhầm sang `PB13`)?
- [ ] Dây UART CH340 đã nối chéo (`PA9 → RXD`, `PA10 → TXD`), **chung `GND`**, và cắm jumper **`VCC–3V3`** trên CH340 chưa?
