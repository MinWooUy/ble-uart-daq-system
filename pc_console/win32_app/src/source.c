/*
 * source.c - Nguồn dữ liệu: giả lập / COM frame binary / COM text log.
 * Cả 3 đều quy về cùng sự kiện EV_DESC + EV_DATA nên phần giao diện không cần biết nguồn nào.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "source.h"

#define QUEUE_LEN 256
#define TEXT_DESC_EVERY 10U // Text log không có DESC: tự phát DESC dựng sẵn mỗi 10 dòng

static CRITICAL_SECTION q_lock;
static bool q_lock_ready = false;
static src_event_t queue[QUEUE_LEN];
static int q_head = 0, q_tail = 0;

static HANDLE worker = NULL;
static HANDLE h_port = INVALID_HANDLE_VALUE;
static volatile LONG stop_flag = 0;
static HWND notify_hwnd = NULL;
static src_kind_t cur_kind = SRC_SIM;

static proto_parser_t parser;
static unsigned frames_ok = 0, frames_err = 0;
static char line[256];
static int line_len = 0;
static unsigned text_lines = 0;
static bool has_v2 = false; // Đã thấy frame tự mô tả 0x05/0x07 thì bỏ qua 0x02

// Bảng kênh của firmware hiện tại (khớp CH_TABLE trong main.c STM32), dùng cho text log / firmware cũ / giả lập
static const proto_chan_desc_t TEXT_DESC[] = {
	{1, PROTO_DRV_ANALOG,  PROTO_PIN(0, 0), PROTO_QTY_TEMP_C,    -2, "NTC"},
	{2, PROTO_DRV_ANALOG,  PROTO_PIN(0, 1), PROTO_QTY_LIGHT_PCT, -1, "LDR"},
	{3, PROTO_DRV_DHT11,   PROTO_PIN(1, 0), PROTO_QTY_TEMP_C,    -1, "DHT_T"},
	{4, PROTO_DRV_DHT11,   PROTO_PIN(1, 0), PROTO_QTY_HUMI_PCT,  -1, "DHT_H"},
	{5, PROTO_DRV_VIRTUAL, 0,               PROTO_QTY_DBM,        0, "RSSI"}
};
#define RSSI_CH_ID 5

// Giả lập: các thành viên nhóm phát BLE (Local Name không dấu như LightBlue), RSSI dao động theo khoảng cách
static const char *SIM_STUDENTS[] = {"23207077:LePhanThanhLiem", "23207062:NguyenVietHung", "23207064:BuiGiaHuy"};

static void push(src_event_t *ev){
	ev->frames_ok = frames_ok;
	ev->frames_err = frames_err;

	EnterCriticalSection(&q_lock);
	int next = (q_head + 1) % QUEUE_LEN;
	if(next != q_tail){ // Đầy thì bỏ sự kiện mới, giao diện đang bận
		queue[q_head] = *ev;
		q_head = next;
	}
	LeaveCriticalSection(&q_lock);
	PostMessageW(notify_hwnd, WM_APP_SRC, 0, 0);
}

// Đọc bộ đếm trực tiếp (kể cả frame bị bỏ qua / lỗi không sinh sự kiện)
void src_stats(unsigned *ok, unsigned *err){
	*ok = frames_ok;
	*err = frames_err;
}

bool src_pop(src_event_t *ev){
	if(!q_lock_ready) return false;
	bool ok = false;
	EnterCriticalSection(&q_lock);
	if(q_tail != q_head){
		*ev = queue[q_tail];
		q_tail = (q_tail + 1) % QUEUE_LEN;
		ok = true;
	}
	LeaveCriticalSection(&q_lock);
	return ok;
}

// Firmware cũ / text log không có DESC: phát bảng kênh dựng sẵn (mỗi 10 mẫu) + giá trị 4 kênh
static void push_fixed_sample(int16_t ntc_x100, int16_t ldr_x10, int16_t dht_t_x10, int16_t dht_h_x10, uint8_t alarm){
	src_event_t ev = {0};
	ev.ts_ms = ts_now_ms();
	if(text_lines++ % TEXT_DESC_EVERY == 0U){
		ev.kind = EV_DESC;
		ev.n = (uint8_t)(sizeof(TEXT_DESC) / sizeof(TEXT_DESC[0]));
		memcpy(ev.desc, TEXT_DESC, sizeof(TEXT_DESC));
		push(&ev);
	}

	uint8_t ntc_st = (alarm & 0x04U) ? 1U : 0U; // bit2 NTC hở/chập
	uint8_t dht_st = (alarm & 0x02U) ? 1U : 0U; // bit1 DHT11 lỗi
	ev.kind = EV_DATA;
	ev.n = 4;
	ev.val[0] = (proto_chan_value_t){1, ntc_st, ntc_x100};
	ev.val[1] = (proto_chan_value_t){2, 0, ldr_x10};
	ev.val[2] = (proto_chan_value_t){3, dht_st, dht_t_x10};
	ev.val[3] = (proto_chan_value_t){4, dht_st, dht_h_x10};
	push(&ev);
}

// "<MSSV>:<Name>:<RSSI>" (ESP32 mới) hoặc "<MSSV>:<Name>" (cũ). RSSI là số sau dấu ':' cuối.
static bool parse_student(const char *data, src_event_t *ev){
	const char *c1 = strchr(data, ':');
	size_t mlen = c1 ? (size_t)(c1 - data) : strlen(data);
	if(mlen == 0 || mlen >= sizeof(ev->mssv)) return false;
	memcpy(ev->mssv, data, mlen);
	ev->mssv[mlen] = '\0';

	const char *name = c1 ? c1 + 1 : "";
	size_t nlen = strlen(name);
	const char *c2 = strrchr(name, ':');
	if(c2 != NULL && c2[1] != '\0'){
		char *end;
		long v = strtol(c2 + 1, &end, 10);
		if(*end == '\0' && v >= -127 && v <= 20){
			ev->rssi = (int)v;
			ev->has_rssi = true;
			nlen = (size_t)(c2 - name);
		}
	}
	if(nlen >= sizeof(ev->name)) nlen = sizeof(ev->name) - 1;
	memcpy(ev->name, name, nlen);
	ev->name[nlen] = '\0';
	return true;
}

// Sinh viên -> bảng điểm danh. RSSI -> kênh 5, trừ khi STM32 đã gửi kênh RSSI qua SENSOR_DATA_V2.
static void push_student(const char *data){
	src_event_t ev = {0};
	ev.ts_ms = ts_now_ms();
	if(!parse_student(data, &ev)) return;
	ev.kind = EV_STUDENT;
	push(&ev);

	if(ev.has_rssi && !has_v2){
		src_event_t d = {0};
		d.ts_ms = ev.ts_ms;
		d.kind = EV_DATA;
		d.n = 1;
		d.val[0] = (proto_chan_value_t){RSSI_CH_ID, 0, (int16_t)ev.rssi};
		push(&d);
	}
}

/* ---- Frame binary: AA 55 SEQ TYPE LEN PAYLOAD CRC 5A (common/protocol) ---- */
static void on_frame(const proto_frame_t *f){
	src_event_t ev = {0};
	ev.ts_ms = ts_now_ms();
	frames_ok++;

	if(f->type == PROTO_MSG_STUDENT_DATA){ // Thấy được khi CH340 nghe đường ESP32 -> STM32 (PA3)
		char data[PROTO_MAX_PAYLOAD + 1];
		memcpy(data, f->payload, f->len);
		data[f->len] = '\0';
		push_student(data);
		return;
	}

	if(f->type == PROTO_MSG_SENSOR_DESC && proto_unpack_sensor_desc(f->payload, f->len, ev.desc, &ev.n)){
		ev.kind = EV_DESC;
		has_v2 = true;
	}else if(f->type == PROTO_MSG_SENSOR_DATA_V2 && proto_unpack_sensor_values(f->payload, f->len, ev.val, &ev.n)){
		ev.kind = EV_DATA;
		has_v2 = true;
	}else{
		// Firmware chưa có frame tự mô tả: dùng SENSOR_DATA 0x02. Firmware mới gửi cả 0x02 lẫn 0x07 thì bỏ 0x02 để không trùng mẫu.
		proto_sensor_data_t d;
		if(!has_v2 && f->type == PROTO_MSG_SENSOR_DATA && proto_unpack_sensor_data(f->payload, f->len, &d)){
			push_fixed_sample(d.ntc_cal_x100, (int16_t)d.ldr_pct_x10, d.dht_temp_x10, (int16_t)d.dht_humi_x10, d.alarm_flags);
		}
		return;
	}
	push(&ev);
}

static void feed_binary(const uint8_t *b, DWORD n){
	for(DWORD i = 0; i < n; i++){
		proto_frame_t f;
		proto_parse_result_t r = proto_parser_feed(&parser, b[i], &f);
		if(r == PROTO_PARSE_OK){
			on_frame(&f);
		}else if(r != PROTO_PARSE_INCOMPLETE){
			frames_err++;
		}
	}
}

/* ---- Text log USART1: "[SENSOR] NTC raw=.. T=34.01C | LDR raw=.. L=80.2% | DHT T=34.2C H=69.0% | alarm=0x00" ---- */
static int16_t to_fixed(double v, double scale){
	return (int16_t)lround(v * scale);
}

static void on_text_line(const char *s){
	const char *st = strstr(s, "[STUDENT]");
	const char *data = st ? strstr(st, "DATA=") : NULL;
	if(data != NULL){ // "[STUDENT] SEQ=12 | DATA=<MSSV>:<Name>:<RSSI>"
		frames_ok++;
		push_student(data + 5);
		return;
	}

	const char *p = strstr(s, "[SENSOR]");
	if(p == NULL) return;

	double t, l, dt, dh;
	unsigned alarm;
	if(sscanf(p, "[SENSOR] NTC raw=%*u T=%lfC | LDR raw=%*u L=%lf%% | DHT T=%lfC H=%lf%% | alarm=0x%x",
	          &t, &l, &dt, &dh, &alarm) != 5){
		frames_err++;
		return;
	}
	frames_ok++;
	push_fixed_sample(to_fixed(t, 100.0), to_fixed(l, 10.0), to_fixed(dt, 10.0), to_fixed(dh, 10.0), (uint8_t)alarm);
}

static void feed_text(const uint8_t *b, DWORD n){
	for(DWORD i = 0; i < n; i++){
		char c = (char)b[i];
		if(c == '\n'){
			line[line_len] = '\0';
			on_text_line(line);
			line_len = 0;
		}else if(c != '\r' && line_len < (int)sizeof(line) - 1){
			line[line_len++] = c;
		}
	}
}

/* ---- Giả lập: tạo frame thật bằng proto_encode rồi đưa qua đúng parser binary ---- */
static void sim_send(uint8_t *seq, uint8_t type, const uint8_t *payload, uint8_t len){
	proto_frame_t f = {0};
	f.seq = ++(*seq);
	f.type = type;
	f.len = len;
	memcpy(f.payload, payload, len);

	uint8_t raw[PROTO_MAX_FRAME_SIZE];
	uint16_t raw_len = proto_encode(&f, raw, sizeof(raw));
	feed_binary(raw, raw_len);
}

static void sim_loop(void){
	uint8_t seq = 0;
	uint8_t p[PROTO_MAX_PAYLOAD];
	int rssi = -60;
	for(unsigned k = 0; !stop_flag; k++){
		double x = k * 0.5; // giây

		if(k % TEXT_DESC_EVERY == 0U){
			uint8_t len = proto_pack_sensor_desc(TEXT_DESC, (uint8_t)(sizeof(TEXT_DESC) / sizeof(TEXT_DESC[0])), p);
			sim_send(&seq, PROTO_MSG_SENSOR_DESC, p, len);
		}

		// ESP32 -> STM32: mỗi 1 s một sinh viên (đưa qua đúng parser frame như khi nghe PA3)
		if(k % 2U == 0U){
			unsigned i = (k / 2U) % (sizeof(SIM_STUDENTS) / sizeof(SIM_STUDENTS[0]));
			rssi = (int)lround(-62.0 - 18.0 * sin(x / 15.0 + i * 2.0));
			char s[PROTO_MAX_PAYLOAD + 1];
			snprintf(s, sizeof(s), "%s:%d", SIM_STUDENTS[i], rssi);
			sim_send(&seq, PROTO_MSG_STUDENT_DATA, (const uint8_t *)s, (uint8_t)strlen(s));
		}

		double ntc = 33.0 + 8.0 * sin(x / 25.0);  // Đỉnh ~41 °C để thấy cảnh báo ngưỡng 40
		double ldr = 50.0 + 40.0 * sin(x / 13.0);
		double dht_t = ntc - 0.6 + 0.3 * sin(x * 1.7);
		double dht_h = 65.0 + 5.0 * sin(x / 30.0);
		uint8_t dht_st = (k % 60U == 59U) ? 1U : 0U; // Thỉnh thoảng DHT11 lỗi

		proto_chan_value_t v[] = {
			{1, 0, to_fixed(ntc, 100.0)},
			{2, 0, to_fixed(ldr, 10.0)},
			{3, dht_st, to_fixed(dht_t, 10.0)},
			{4, dht_st, to_fixed(dht_h, 10.0)},
			{RSSI_CH_ID, 0, (int16_t)rssi} // Giống firmware mới: STM32 đưa RSSI gần nhất vào SENSOR_DATA_V2
		};
		uint8_t len = proto_pack_sensor_values(v, (uint8_t)(sizeof(v) / sizeof(v[0])), p);
		sim_send(&seq, PROTO_MSG_SENSOR_DATA_V2, p, len);

		for(int i = 0; i < 10 && !stop_flag; i++) Sleep(50); // 500 ms/mẫu
	}
}

static DWORD WINAPI worker_proc(LPVOID arg){
	(void)arg;
	src_event_t ev = {0};

	if(cur_kind == SRC_SIM){
		sim_loop();
	}else{
		uint8_t buf[256];
		while(!stop_flag){
			DWORD n = 0;
			if(!ReadFile(h_port, buf, sizeof(buf), &n, NULL)){
				ev.port_lost = true;
				break;
			}
			if(cur_kind == SRC_COM_BINARY){
				feed_binary(buf, n);
			}else{
				feed_text(buf, n);
			}
		}
	}

	ev.kind = EV_CLOSED;
	push(&ev);
	return 0;
}

static DWORD open_port(const wchar_t *port, DWORD baud){
	wchar_t path[32];
	_snwprintf(path, 32, L"\\\\.\\%ls", port);
	path[31] = 0;

	h_port = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if(h_port == INVALID_HANDLE_VALUE) return GetLastError();

	DCB dcb = {0};
	dcb.DCBlength = sizeof(dcb);
	GetCommState(h_port, &dcb);
	dcb.BaudRate = baud;
	dcb.ByteSize = 8;
	dcb.Parity = NOPARITY;
	dcb.StopBits = ONESTOPBIT;
	dcb.fBinary = TRUE;
	dcb.fParity = FALSE;
	dcb.fOutxCtsFlow = FALSE;
	dcb.fOutxDsrFlow = FALSE;
	dcb.fDtrControl = DTR_CONTROL_DISABLE;
	dcb.fRtsControl = RTS_CONTROL_DISABLE;
	dcb.fOutX = FALSE;
	dcb.fInX = FALSE;

	COMMTIMEOUTS to = {0};
	to.ReadIntervalTimeout = 20;
	to.ReadTotalTimeoutConstant = 100; // ReadFile trả về tối đa sau 100 ms để kiểm tra stop_flag

	if(!SetCommState(h_port, &dcb) || !SetCommTimeouts(h_port, &to)){
		DWORD err = GetLastError();
		CloseHandle(h_port);
		h_port = INVALID_HANDLE_VALUE;
		return err;
	}
	PurgeComm(h_port, PURGE_RXCLEAR | PURGE_TXCLEAR);
	return 0;
}

DWORD src_start(src_kind_t kind, const wchar_t *port, DWORD baud, HWND notify){
	if(!q_lock_ready){
		InitializeCriticalSection(&q_lock);
		q_lock_ready = true;
	}
	src_stop();

	cur_kind = kind;
	notify_hwnd = notify;
	stop_flag = 0;
	frames_ok = frames_err = 0;
	line_len = 0;
	text_lines = 0;
	has_v2 = false;
	proto_parser_init(&parser);

	if(kind != SRC_SIM){
		DWORD err = open_port(port, baud);
		if(err != 0) return err;
	}

	worker = CreateThread(NULL, 0, worker_proc, NULL, 0, NULL);
	if(worker == NULL){
		DWORD err = GetLastError();
		src_stop();
		return err;
	}
	return 0;
}

void src_stop(void){
	InterlockedExchange(&stop_flag, 1);
	if(worker != NULL){
		WaitForSingleObject(worker, 3000);
		CloseHandle(worker);
		worker = NULL;
	}
	if(h_port != INVALID_HANDLE_VALUE){
		CloseHandle(h_port);
		h_port = INVALID_HANDLE_VALUE;
	}
}

// Danh sách cổng COM đang có, đọc từ registry HARDWARE\DEVICEMAP\SERIALCOMM
int src_list_ports(wchar_t ports[][16], int max){
	HKEY key;
	int n = 0;
	if(RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) != ERROR_SUCCESS){
		return 0;
	}
	for(DWORD i = 0; n < max; i++){
		wchar_t name[128];
		DWORD name_len = 128, type = 0, data_len = sizeof(ports[n]);
		LONG rc = RegEnumValueW(key, i, name, &name_len, NULL, &type, (BYTE *)ports[n], &data_len);
		if(rc == ERROR_NO_MORE_ITEMS) break;
		if(rc == ERROR_SUCCESS && type == REG_SZ){
			ports[n][15] = 0;
			n++;
		}
	}
	RegCloseKey(key);
	return n;
}
