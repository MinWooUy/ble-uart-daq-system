import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

SCRIPTS_DIR = Path(__file__).resolve().parent
ROOT_DIR = SCRIPTS_DIR.parent
BUILD_DIR = ROOT_DIR / "build"
EXE_EXT = ".exe" if os.name == "nt" else "" # windows dùng .exe, linux/macOS không có đuôi

CFLAGS = ["-std=c99", "-Wall", "-Wextra", "-Werror"]

# Khai báo danh sách test
TESTS = {
	"ring_buffer":{
	"sources": [
		"common/ring_buffer/ring_buffer.c", 
		"tests/common/tb_ring_buffer.c"
		], 
		"includes": [
			"common/ring_buffer"
		],
	},

	"protocol":{
	"sources": [
		"common/protocol/crc8.c",
		"common/protocol/protocol.c",
		"tests/common/tb_protocol.c"
		],
		"includes":[
			"common/protocol"
		],
	},
	"flash_storage":{
	"sources": [
		"common/protocol/crc8.c",
		"common/protocol/protocol.c",
		"common/storage/flash_storage.c",
		"tests/common/tb_flash_storage.c"
		],
		"includes":[
			"common/protocol",
			"common/storage"
		],
	},
	"sensor_calc":{
	"sources": [
		"common/sensor/sensor_calc.c",
		"tests/common/tb_sensor_calc.c"
		],
		"includes":[
			"common/sensor"
		],
		"libs": ["-lm"],
	},
	# Sau này viết xong protocol chỉ cần thêm 1 mục protocol vào đây
}

def find_compiler() ->str:
	""" Ưu tiên biến môi trường CC, nếu không tự tìm gcc -> cc -> clang."""
	candidates = [os.environ.get("CC"), "gcc", "cc", "clang"]
	for c in candidates:
		if c and shutil.which(c):
			return c
	print("[ERROR] Không tìm thấy trình biên dịch C (gcc/cc/clang) trong PATH.")
	sys.exit(1)

def run_one_test(compiler: str, name: str, cfg: dict) -> bool:
	BUILD_DIR.mkdir(parents=True, exist_ok=True)
	out_bin = BUILD_DIR / f"tb_{name}{EXE_EXT}"

	# Ghép lệnh biên dịch dạng list (an toàn với dấu cách, chạy như nhau ở CMD/PS/Bash/Linux)
	cmd = [compiler, *CFLAGS]
	for inc in cfg["includes"]:
		cmd.append(f"-I{ROOT_DIR / inc}")
	for src in cfg["sources"]:
		cmd.append(str(ROOT_DIR / src))
	cmd.extend(["-o", str(out_bin)])
	cmd.extend(cfg.get("libs", [])) # Thư viện link thêm (VD: -lm cho logf)

	print(f"\n=== [{name}] Compiling... ===")
	if subprocess.run(cmd).returncode != 0:
		print(f"[FAIL] compile failed: {name}")
		return False

	print(f"=== [{name}] Running... ===")
	if subprocess.run([str(out_bin)]).returncode != 0:
		print(f"[FAIL] Test failed: {name}")
		return False

	print(f"[PASS] {name}")
	return True

def main() ->int:
	parser = argparse.ArgumentParser(description="Build & run pure-C unit tests")
	parser.add_argument("targets", nargs="*", help="Tên module cần test (bỏ trống = chạy tất cả)")
	parser.add_argument("--clean", action="store_true", help="Xóa thư mục tests/build")
	args = parser.parse_args()

	if args.clean:
		shutil.rmtree(BUILD_DIR, ignore_errors=True)
		print("Cleaned tests/build")
		return 0

	selected = args.targets if args.targets else list(TESTS.keys())
	for name in selected:
		if name not in TESTS:
			print(f"[ERROR] Không có test '{name}'. Các test hiện có: {list(TESTS.keys())}")
			return 1

	compiler = find_compiler()
	all_ok = True
	for name in selected:
		if not run_one_test(compiler, name, TESTS[name]):
			all_ok = False

	print("\n" + ("ALL TESTS PASSED!" if all_ok else "SOME TESTS FAILED!"))
	return 0 if all_ok else 1

if __name__ == "__main__":
	sys.exit(main())