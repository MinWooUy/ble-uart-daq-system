#ifndef APP_H
#define APP_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "protocol.h"

#define MAX_CH 16
#define WM_APP_SRC (WM_APP + 1) // Luồng đọc dữ liệu báo có sự kiện mới trong hàng đợi

enum { ALARM_NONE = 0, ALARM_LIMIT = 1, ALARM_FAULT = 2 };

// Một kênh = 1 dòng bảng ánh xạ. Phần "fw" lấy từ SENSOR_DESC của STM32,
// phần hiển thị/cảnh báo do người dùng chỉnh, cả hai lưu trong SQLite (bảng channels).
typedef struct{
	bool used;
	int ch_id;
	char fw_name[PROTO_CHAN_NAME_LEN + 1];
	int driver, pin, quantity, scale_exp;

	wchar_t name[32];
	wchar_t unit[16];
	COLORREF color;
	bool visible;
	double gain, offset;       // Hiển thị = gain x giá trị vật lý + offset
	bool use_lo, use_hi;
	double alarm_lo, alarm_hi;

	// Runtime, không lưu
	bool has_value;
	double value;              // Giá trị vật lý = raw x 10^scale_exp
	int status;
	int alarm;
}channel_t;

// Một dòng bảng điểm danh BLE (từ STUDENT_DATA của ESP32), lưu SQLite bảng students
#define MAX_STUDENTS 256

typedef struct{
	char mssv[16];
	wchar_t name[48];
	bool has_rssi;
	int rssi;
	long long first_seen, last_seen;
	int count;
}student_t;

// Thời gian lưu DB: ms từ 1970 (UTC). Hiển thị theo giờ máy.
static inline long long ts_now_ms(void){
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	ULARGE_INTEGER u;
	u.LowPart = ft.dwLowDateTime;
	u.HighPart = ft.dwHighDateTime;
	return (long long)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}

static inline void ts_to_local(long long ms, SYSTEMTIME *st){
	ULARGE_INTEGER u;
	u.QuadPart = (ULONGLONG)ms * 10000ULL + 116444736000000000ULL;
	FILETIME ft, lft;
	ft.dwLowDateTime = u.LowPart;
	ft.dwHighDateTime = u.HighPart;
	FileTimeToLocalFileTime(&ft, &lft);
	FileTimeToSystemTime(&lft, st);
}

static inline long long ts_from_local(const SYSTEMTIME *st){
	FILETIME lft, ft;
	SystemTimeToFileTime(st, &lft);
	LocalFileTimeToFileTime(&lft, &ft);
	ULARGE_INTEGER u;
	u.LowPart = ft.dwLowDateTime;
	u.HighPart = ft.dwHighDateTime;
	return (long long)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}

#endif /* APP_H */
