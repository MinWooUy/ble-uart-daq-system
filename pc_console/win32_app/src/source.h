#ifndef SOURCE_H
#define SOURCE_H

#include "app.h"

// Nguồn dữ liệu chạy trên 1 luồng riêng, đẩy sự kiện vào hàng đợi rồi PostMessage(WM_APP_SRC)
typedef enum { SRC_SIM = 0, SRC_COM_BINARY, SRC_COM_TEXT } src_kind_t;
typedef enum { EV_DESC, EV_DATA, EV_STUDENT, EV_CLOSED } ev_kind_t;

typedef struct{
	ev_kind_t kind;
	long long ts_ms;
	uint8_t n;
	proto_chan_desc_t desc[PROTO_MAX_CHANNELS];
	proto_chan_value_t val[PROTO_MAX_CHANNELS];
	// EV_STUDENT: từ STUDENT_DATA "<MSSV>:<Name>[:<RSSI>]"
	char mssv[16];
	char name[48];
	int rssi;
	bool has_rssi;
	unsigned frames_ok, frames_err;
	bool port_lost; // EV_CLOSED do rút cáp / lỗi đọc cổng
}src_event_t;

// Trả 0 nếu chạy được, ngược lại là mã GetLastError() khi mở cổng COM
DWORD src_start(src_kind_t kind, const wchar_t *port, DWORD baud, HWND notify);
void src_stop(void);
bool src_pop(src_event_t *ev);
void src_stats(unsigned *ok, unsigned *err);
int src_list_ports(wchar_t ports[][16], int max);

#endif /* SOURCE_H */
