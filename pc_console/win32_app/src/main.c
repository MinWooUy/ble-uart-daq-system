/*
 * main.c - DAQ Viewer: App PC hiển thị dữ liệu cảm biến tự mô tả từ STM32.
 *
 * STM32 gửi SENSOR_DESC (có kênh nào, driver gì, chân nào, đơn vị, tên) + SENSOR_DATA_V2 (giá trị theo ID).
 * App tự dựng bảng kênh từ DESC, người dùng chỉ đặt tên/màu/hệ số/ngưỡng, lưu trong SQLite.
 * Giao diện: thanh công cụ + đồ thị GDI (chart.c) + bảng kênh ListView + thanh trạng thái.
 */

#include "app.h" // windows.h phải đứng trước windowsx.h/commctrl.h
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include <wchar.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include "chart.h"
#include "source.h"
#include "db.h"

enum{
	IDC_SRC = 101, IDC_PORT, IDC_SCAN, IDC_CONNECT, IDC_CHANNELS, IDC_HISTORY, IDC_REALTIME, IDC_CSV,
	IDC_LIST, IDC_CHART, IDC_STATUS, IDC_STUDENTS, IDC_CLEAR_STU,
	IDC_D_NAME = 201, IDC_D_UNIT, IDC_D_SWATCH, IDC_D_COLOR, IDC_D_GAIN, IDC_D_OFFSET,
	IDC_D_USELO, IDC_D_LO, IDC_D_USEHI, IDC_D_HI, IDC_D_VISIBLE, IDC_D_DELETE,
	IDC_H_FROM = 301, IDC_H_TO, IDC_H_1H, IDC_H_24H, IDC_H_7D
};

#define APP_TITLE L"DAQ Viewer - STM32 sensor"
#define BAUD 115200U
#define TIMER_REFRESH 1
#define RT_BACKFILL_MS (3600LL * 1000LL) // Về Realtime: nạp lại 1 giờ gần nhất từ DB
#define HIST_MAX_POINTS 20000LL          // Lịch sử dài: gộp trung bình để còn ~20000 điểm/kênh

static HINSTANCE g_inst;
static HWND g_main, g_src, g_port, g_scan, g_connect, g_chart, g_list, g_status, g_students;
static student_t g_stu[MAX_STUDENTS];
static int g_nstu = 0;
static bool g_persist = true;     // Giả lập không ghi DB để không lẫn với dữ liệu thật
static unsigned g_ble_count = 0;  // Số gói STUDENT_DATA nhận được trong lần kết nối này
static long long g_ble_last = 0;
static char g_ble_last_mssv[16] = "";
static HFONT g_font;
static int g_dpi = 96;
static channel_t g_ch[MAX_CH];
static bool g_connected = false, g_realtime = true, g_list_guard = false;
static long long g_hist_from = 0, g_hist_to = 0;
static unsigned g_samples = 0, g_frames_ok = 0, g_frames_err = 0;
static wchar_t g_conn_text[64] = L"";
static wchar_t g_last_msg[96] = L"";
static wchar_t g_db_path[MAX_PATH];

static const COLORREF PALETTE[] = {
	RGB(214, 39, 40), RGB(31, 119, 180), RGB(44, 160, 44), RGB(148, 103, 189),
	RGB(255, 127, 14), RGB(23, 190, 207), RGB(140, 86, 75), RGB(227, 119, 194)
};

/* ---------------- Tiện ích ---------------- */

static int S(int v){
	return MulDiv(v, g_dpi, 96);
}

static void wfmt(wchar_t *buf, size_t n, const wchar_t *fmt, ...){
	va_list ap;
	va_start(ap, fmt);
	_vsnwprintf(buf, n, fmt, ap);
	va_end(ap);
	buf[n - 1] = 0;
}

// Tạo control con, tọa độ theo đơn vị 96 DPI
static HWND mk(HWND parent, DWORD ex, const wchar_t *cls, const wchar_t *text, DWORD style,
               int x, int y, int w, int h, int id){
	HWND hw = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h),
	                          parent, (HMENU)(INT_PTR)id, g_inst, NULL);
	SendMessageW(hw, WM_SETFONT, (WPARAM)g_font, FALSE);
	return hw;
}

static int ch_slot(const channel_t *c){
	return (int)(c - g_ch);
}

static channel_t *ch_find(int ch_id){
	for(int i = 0; i < MAX_CH; i++){
		if(g_ch[i].used && g_ch[i].ch_id == ch_id) return &g_ch[i];
	}
	return NULL;
}

static channel_t *ch_alloc(int ch_id){
	for(int i = 0; i < MAX_CH; i++){
		if(!g_ch[i].used){
			memset(&g_ch[i], 0, sizeof(g_ch[i]));
			g_ch[i].used = true;
			g_ch[i].ch_id = ch_id;
			return &g_ch[i];
		}
	}
	return NULL;
}

static double disp(const channel_t *c, double phys){
	return c->gain * phys + c->offset;
}

static int decimals(const channel_t *c){
	int d = -c->scale_exp;
	if(d < 0) d = 0;
	if(d > 3) d = 3;
	if((c->gain != 1.0 || c->offset != 0.0) && d < 2) d = 2;
	return d;
}

static const wchar_t *qty_unit(int q){
	switch(q){
		case PROTO_QTY_TEMP_C: return L"°C";
		case PROTO_QTY_LIGHT_PCT: return L"%";
		case PROTO_QTY_HUMI_PCT: return L"%RH";
		case PROTO_QTY_VOLT: return L"V";
		case PROTO_QTY_DBM: return L"dBm";
		default: return L"";
	}
}

static const wchar_t *drv_name(int d){
	switch(d){
		case PROTO_DRV_VIRTUAL: return L"VIRTUAL";
		case PROTO_DRV_ANALOG: return L"ANALOG";
		case PROTO_DRV_DIGITAL: return L"DIGITAL";
		case PROTO_DRV_DHT11: return L"DHT11";
		default: return L"?";
	}
}

static void pin_text(const channel_t *c, wchar_t *buf, size_t n){
	if(c->driver == PROTO_DRV_VIRTUAL) wfmt(buf, n, L"-");
	else wfmt(buf, n, L"P%lc%d", (wchar_t)(L'A' + (c->pin >> 4)), c->pin & 0x0F);
}

static void ch_eval(channel_t *c){
	if(!c->has_value){
		c->alarm = ALARM_NONE;
	}else if(c->status != 0){
		c->alarm = ALARM_FAULT;
	}else{
		double v = disp(c, c->value);
		c->alarm = ((c->use_hi && v > c->alarm_hi) || (c->use_lo && v < c->alarm_lo)) ? ALARM_LIMIT : ALARM_NONE;
	}
}

/* ---------------- Bảng kênh (ListView) ---------------- */

static int list_find(int slot){
	LVFINDINFOW fi = {0};
	fi.flags = LVFI_PARAM;
	fi.lParam = slot;
	return (int)SendMessageW(g_list, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&fi);
}

static int list_slot(int item){
	LVITEMW it = {0};
	it.mask = LVIF_PARAM;
	it.iItem = item;
	if(!SendMessageW(g_list, LVM_GETITEMW, 0, (LPARAM)&it)) return -1;
	return (int)it.lParam;
}

static void list_set(int item, int col, const wchar_t *text){
	LVITEMW it = {0};
	it.iSubItem = col;
	it.pszText = (LPWSTR)text;
	SendMessageW(g_list, LVM_SETITEMTEXTW, (WPARAM)item, (LPARAM)&it);
}

static void list_update(int slot){
	int item = list_find(slot);
	if(item < 0) return;
	const channel_t *c = &g_ch[slot];
	wchar_t b[96];

	wfmt(b, 96, L"%d", c->ch_id);
	list_set(item, 0, b);
	list_set(item, 1, c->name);
	if(c->has_value) wfmt(b, 96, L"%.*f", decimals(c), disp(c, c->value));
	else wfmt(b, 96, L"-");
	list_set(item, 2, b);
	list_set(item, 3, c->unit);
	pin_text(c, b, 96);
	list_set(item, 4, b);
	list_set(item, 5, drv_name(c->driver));

	if(!c->has_value) wfmt(b, 96, L"Chờ dữ liệu");
	else if(c->alarm == ALARM_FAULT) wfmt(b, 96, L"Lỗi cảm biến (status=%d)", c->status);
	else if(c->alarm == ALARM_LIMIT) wfmt(b, 96, L"VƯỢT NGƯỠNG");
	else wfmt(b, 96, L"OK");
	list_set(item, 6, b);

	if(c->use_lo && c->use_hi) wfmt(b, 96, L"< %g | > %g", c->alarm_lo, c->alarm_hi);
	else if(c->use_lo) wfmt(b, 96, L"< %g", c->alarm_lo);
	else if(c->use_hi) wfmt(b, 96, L"> %g", c->alarm_hi);
	else wfmt(b, 96, L"-");
	list_set(item, 7, b);

	g_list_guard = true;
	ListView_SetCheckState(g_list, item, c->visible);
	g_list_guard = false;
}

static void list_rebuild(void){
	g_list_guard = true;
	SendMessageW(g_list, LVM_DELETEALLITEMS, 0, 0);
	int item = 0;
	for(int id = 0; id <= 255; id++){
		channel_t *c = ch_find(id);
		if(c == NULL) continue;
		LVITEMW it = {0};
		it.mask = LVIF_TEXT | LVIF_PARAM;
		it.iItem = item++;
		it.lParam = ch_slot(c);
		it.pszText = L"";
		SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
	}
	g_list_guard = false;
	for(int i = 0; i < MAX_CH; i++){
		if(g_ch[i].used) list_update(i);
	}
}

// Tô nền đỏ khi vượt ngưỡng, cam khi lỗi cảm biến; cột Tên tô theo màu đường đồ thị
static LRESULT list_customdraw(NMLVCUSTOMDRAW *cd){
	switch(cd->nmcd.dwDrawStage){
		case CDDS_PREPAINT:
			return CDRF_NOTIFYITEMDRAW;
		case CDDS_ITEMPREPAINT:
			return CDRF_NOTIFYSUBITEMDRAW;
		case CDDS_ITEMPREPAINT | CDDS_SUBITEM:{
			int slot = (int)cd->nmcd.lItemlParam;
			const channel_t *c = (slot >= 0 && slot < MAX_CH && g_ch[slot].used) ? &g_ch[slot] : NULL;
			if(c != NULL && c->alarm == ALARM_LIMIT) cd->clrTextBk = RGB(255, 205, 205);
			else if(c != NULL && c->alarm == ALARM_FAULT) cd->clrTextBk = RGB(255, 236, 190);
			else cd->clrTextBk = GetSysColor(COLOR_WINDOW);
			cd->clrText = (c != NULL && cd->iSubItem == 1) ? c->color : GetSysColor(COLOR_WINDOWTEXT);
			return CDRF_NEWFONT;
		}
	}
	return CDRF_DODEFAULT;
}

/* ---------------- Bảng điểm danh BLE: MSSV | Họ tên | RSSI | Thời gian ---------------- */

static void stu_set(int item, int col, const wchar_t *text){
	LVITEMW it = {0};
	it.iSubItem = col;
	it.pszText = (LPWSTR)text;
	SendMessageW(g_students, LVM_SETITEMTEXTW, (WPARAM)item, (LPARAM)&it);
}

static void stu_update(int idx){
	LVFINDINFOW fi = {0};
	fi.flags = LVFI_PARAM;
	fi.lParam = idx;
	int item = (int)SendMessageW(g_students, LVM_FINDITEMW, (WPARAM)-1, (LPARAM)&fi);
	if(item < 0) return;

	const student_t *s = &g_stu[idx];
	wchar_t b[64];
	MultiByteToWideChar(CP_UTF8, 0, s->mssv, -1, b, 64);
	stu_set(item, 0, b);
	stu_set(item, 1, s->name);
	if(s->has_rssi) wfmt(b, 64, L"%d", s->rssi);
	else wfmt(b, 64, L"-");
	stu_set(item, 2, b);
	SYSTEMTIME st, today;
	ts_to_local(s->last_seen, &st);
	GetLocalTime(&today);
	if(st.wDay == today.wDay && st.wMonth == today.wMonth && st.wYear == today.wYear){
		wfmt(b, 64, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
	}else{
		wfmt(b, 64, L"%02d/%02d %02d:%02d", st.wDay, st.wMonth, st.wHour, st.wMinute);
	}
	stu_set(item, 3, b);
}

static void stu_insert_top(int idx){
	LVITEMW it = {0};
	it.mask = LVIF_TEXT | LVIF_PARAM;
	it.iItem = 0;
	it.lParam = idx;
	it.pszText = L"";
	SendMessageW(g_students, LVM_INSERTITEMW, 0, (LPARAM)&it);
	stu_update(idx);
}

static void stu_rebuild(void){
	SendMessageW(g_students, LVM_DELETEALLITEMS, 0, 0);
	for(int i = g_nstu - 1; i >= 0; i--) stu_insert_top(i); // g_stu xếp mới nhất trước
}

static void on_student(const src_event_t *ev){
	int idx = -1;
	for(int i = 0; i < g_nstu; i++){
		if(strcmp(g_stu[i].mssv, ev->mssv) == 0){ idx = i; break; }
	}
	bool is_new = (idx < 0);
	if(is_new){
		if(g_nstu >= MAX_STUDENTS) return;
		idx = g_nstu++;
		memset(&g_stu[idx], 0, sizeof(g_stu[idx]));
		lstrcpynA(g_stu[idx].mssv, ev->mssv, sizeof(g_stu[idx].mssv));
		g_stu[idx].first_seen = ev->ts_ms;
	}

	student_t *s = &g_stu[idx];
	MultiByteToWideChar(CP_UTF8, 0, ev->name, -1, s->name, 48);
	if(ev->has_rssi){
		s->rssi = ev->rssi;
		s->has_rssi = true;
	}
	s->last_seen = ev->ts_ms;
	s->count++;
	if(g_persist) db_save_student(s);

	g_ble_count++;
	g_ble_last = ev->ts_ms;
	lstrcpynA(g_ble_last_mssv, ev->mssv, sizeof(g_ble_last_mssv));

	if(is_new) stu_insert_top(idx);
	else stu_update(idx);
}

/* ---------------- Đồ thị ---------------- */

static void chart_sync(int slot){
	const channel_t *c = &g_ch[slot];
	chart_set_series(g_chart, slot, c->used ? c->name : L"", c->unit, c->color, c->used && c->visible);
}

static void on_db_sample(long long ts, int ch_id, double v, int status, void *ctx){
	(void)status;
	(void)ctx;
	const channel_t *c = ch_find(ch_id);
	if(c != NULL) chart_add(g_chart, ch_slot(c), (double)ts / 1000.0, disp(c, v));
}

// Nạp lại đồ thị từ DB: Realtime lấy 1 giờ gần nhất, Lịch sử lấy khoảng đã chọn
static void reload_chart(void){
	chart_clear(g_chart);
	for(int i = 0; i < MAX_CH; i++) chart_sync(i);

	if(g_realtime){
		long long now = ts_now_ms();
		chart_set_gap(g_chart, 15.0);
		db_query(now - RT_BACKFILL_MS, now, 0, true, on_db_sample, NULL);
		chart_set_realtime(g_chart);
	}else{
		long long bucket = (g_hist_to - g_hist_from) / HIST_MAX_POINTS;
		if(bucket < 1000) bucket = 0;
		chart_set_gap(g_chart, fmax(15.0, 3.0 * (double)bucket / 1000.0));
		db_query(g_hist_from, g_hist_to, bucket, true, on_db_sample, NULL);
		chart_fit(g_chart, (double)g_hist_from / 1000.0, (double)g_hist_to / 1000.0);
	}
}

/* ---------------- Thanh trạng thái ---------------- */

static void update_status(void){
	wchar_t b[256];
	if(g_connected) wfmt(b, 256, L"● Đang nhận: %ls", g_conn_text);
	else if(g_last_msg[0]) wfmt(b, 256, L"○ %ls", g_last_msg);
	else wfmt(b, 256, L"○ Chưa kết nối");
	SendMessageW(g_status, SB_SETTEXTW, 0, (LPARAM)b);

	wfmt(b, 256, L"Frame OK: %u · lỗi: %u", g_frames_ok, g_frames_err);
	SendMessageW(g_status, SB_SETTEXTW, 1, (LPARAM)b);
	wfmt(b, 256, L"Mẫu đã lưu: %u", g_samples);
	SendMessageW(g_status, SB_SETTEXTW, 2, (LPARAM)b);

	// Cho biết đã nhận STUDENT_DATA (BLE) chưa trong lần kết nối này
	if(g_ble_count == 0){
		wfmt(b, 256, L"BLE: chưa nhận gói nào");
	}else{
		SYSTEMTIME st;
		ts_to_local(g_ble_last, &st);
		wfmt(b, 256, L"BLE: %u gói · gần nhất %hs lúc %02d:%02d:%02d",
		     g_ble_count, g_ble_last_mssv, st.wHour, st.wMinute, st.wSecond);
	}
	SendMessageW(g_status, SB_SETTEXTW, 3, (LPARAM)b);

	wchar_t names[160] = L"";
	int n = 0;
	for(int i = 0; i < MAX_CH; i++){
		if(g_ch[i].used && g_ch[i].alarm != ALARM_NONE){
			if(n++ > 0) wcsncat(names, L", ", 159 - wcslen(names));
			wcsncat(names, g_ch[i].name, 159 - wcslen(names));
		}
	}
	if(n > 0) wfmt(b, 256, L"CẢNH BÁO %d kênh: %ls", n, names);
	else wfmt(b, 256, L"DB: %ls", g_db_path);
	SendMessageW(g_status, SB_SETTEXTW, 4, (LPARAM)b);
}

/* ---------------- Sự kiện từ nguồn dữ liệu ---------------- */

static void ch_defaults(channel_t *c, const char *fw, int quantity){
	MultiByteToWideChar(CP_ACP, 0, fw, -1, c->name, 32);
	if(c->name[0] == 0) wfmt(c->name, 32, L"CH%d", c->ch_id);
	lstrcpynW(c->unit, qty_unit(quantity), 16);
	c->color = PALETTE[(unsigned)(c->ch_id - 1) % (sizeof(PALETTE) / sizeof(PALETTE[0]))];
	c->visible = true;
	c->gain = 1.0;
	c->offset = 0.0;
	c->use_lo = c->use_hi = false;
	c->alarm_lo = c->alarm_hi = 0.0;
	c->has_value = false;
	if(quantity == PROTO_QTY_TEMP_C){ // Khớp ngưỡng mặc định 40 °C của firmware
		c->use_hi = true;
		c->alarm_hi = 40.0;
	}else if(quantity == PROTO_QTY_DBM){ // Sóng BLE yếu
		c->use_lo = true;
		c->alarm_lo = -85.0;
	}
}

// DESC: kênh mới thì tạo dòng ánh xạ mặc định, kênh cũ đổi chân/driver thì cập nhật, giữ cấu hình người dùng
static void on_desc(const src_event_t *ev){
	bool rebuild = false;
	for(int i = 0; i < ev->n; i++){
		const proto_chan_desc_t *d = &ev->desc[i];
		char fw[PROTO_CHAN_NAME_LEN + 1] = {0};
		memcpy(fw, d->name, PROTO_CHAN_NAME_LEN);

		channel_t *c = ch_find(d->ch_id);
		bool is_new = (c == NULL);
		if(is_new){
			c = ch_alloc(d->ch_id);
			if(c == NULL) continue;
			ch_defaults(c, fw, d->quantity);
			rebuild = true;
		}else if(c->driver == d->driver && c->pin == d->pin && c->quantity == d->quantity &&
		         c->scale_exp == d->scale_exp && strcmp(c->fw_name, fw) == 0){
			continue;
		}else if(c->quantity != d->quantity || strcmp(c->fw_name, fw) != 0){
			ch_defaults(c, fw, d->quantity); // ID cũ nhưng là cảm biến khác: đặt lại tên/đơn vị/ngưỡng
		}

		c->driver = d->driver;
		c->pin = d->pin;
		c->quantity = d->quantity;
		c->scale_exp = d->scale_exp;
		lstrcpynA(c->fw_name, fw, sizeof(c->fw_name));
		db_save_channel(c);
		chart_sync(ch_slot(c));
		if(!is_new) list_update(ch_slot(c));
	}
	if(rebuild) list_rebuild();
}

static void on_data(const src_event_t *ev){
	for(int i = 0; i < ev->n; i++){
		const proto_chan_value_t *v = &ev->val[i];
		channel_t *c = ch_find(v->ch_id);
		if(c == NULL) continue; // Chưa có DESC cho kênh này: chờ DESC kế tiếp

		int old_alarm = c->alarm;
		c->value = v->value * pow(10.0, c->scale_exp);
		c->status = v->status;
		c->has_value = true;
		ch_eval(c);
		if(c->alarm != ALARM_NONE && old_alarm == ALARM_NONE) MessageBeep(MB_ICONWARNING);

		if(g_persist){
			db_insert_sample(ev->ts_ms, c->ch_id, c->value, c->status);
			g_samples++;
		}
		if(g_realtime && c->status == 0){
			chart_add(g_chart, ch_slot(c), (double)ev->ts_ms / 1000.0, disp(c, c->value));
		}
		list_update(ch_slot(c));
	}
}

static void set_connected(bool on){
	g_connected = on;
	int kind = (int)SendMessageW(g_src, CB_GETCURSEL, 0, 0);
	SetWindowTextW(g_connect, on ? L"Ngắt" : L"Kết nối");
	EnableWindow(g_src, !on);
	EnableWindow(g_port, !on && kind != SRC_SIM);
	EnableWindow(g_scan, !on && kind != SRC_SIM);
	update_status();
}

static void drain_events(void){
	src_event_t ev;
	db_begin();
	while(src_pop(&ev)){
		g_frames_ok = ev.frames_ok;
		g_frames_err = ev.frames_err;
		switch(ev.kind){
			case EV_DESC: on_desc(&ev); break;
			case EV_DATA: on_data(&ev); break;
			case EV_STUDENT: on_student(&ev); break;
			case EV_CLOSED:
				if(g_connected){
					src_stop();
					wfmt(g_last_msg, 96, ev.port_lost ? L"Mất kết nối cổng COM" : L"Đã ngắt");
					set_connected(false);
				}
				break;
		}
	}
	db_commit();
	update_status();
}

static void scan_ports(void){
	wchar_t cur[16] = L"";
	GetWindowTextW(g_port, cur, 16);
	SendMessageW(g_port, CB_RESETCONTENT, 0, 0);

	wchar_t ports[32][16];
	int n = src_list_ports(ports, 32), sel = 0;
	for(int i = 0; i < n; i++){
		SendMessageW(g_port, CB_ADDSTRING, 0, (LPARAM)ports[i]);
		if(wcscmp(ports[i], cur) == 0) sel = i;
	}
	SendMessageW(g_port, CB_SETCURSEL, n > 0 ? (WPARAM)sel : (WPARAM)-1, 0);
}

static void do_connect(void){
	if(g_connected){
		src_stop();
		wfmt(g_last_msg, 96, L"Đã ngắt");
		set_connected(false);
		return;
	}

	int kind = (int)SendMessageW(g_src, CB_GETCURSEL, 0, 0);
	wchar_t port[16] = L"";
	GetWindowTextW(g_port, port, 16);
	if(kind != SRC_SIM && port[0] == 0){
		MessageBoxW(g_main, L"Chưa chọn cổng COM. Cắm CH340 rồi bấm Quét.", APP_TITLE, MB_ICONWARNING);
		return;
	}

	DWORD err = src_start((src_kind_t)kind, port, BAUD, g_main);
	if(err != 0){
		wchar_t m[256];
		if(err == ERROR_ACCESS_DENIED){
			wfmt(m, 256, L"Không mở được %ls: cổng đang bị chương trình khác giữ.\n"
			             L"Đóng Console của STM32CubeIDE / PuTTY rồi thử lại.", port);
		}else if(err == ERROR_FILE_NOT_FOUND){
			wfmt(m, 256, L"Không mở được %ls: cổng không tồn tại. Bấm Quét để cập nhật.", port);
		}else{
			wfmt(m, 256, L"Không mở được %ls (lỗi %lu).", port, err);
		}
		MessageBoxW(g_main, m, APP_TITLE, MB_ICONERROR);
		return;
	}

	if(kind == SRC_SIM) wfmt(g_conn_text, 64, L"Giả lập (không lưu DB)");
	else wfmt(g_conn_text, 64, L"%ls %u · %ls", port, BAUD, kind == SRC_COM_BINARY ? L"frame binary" : L"text log");
	g_frames_ok = g_frames_err = 0;
	g_ble_count = 0;
	g_ble_last = 0;

	// Mỗi lần kết nối: nạp lại bảng điểm danh từ DB (bỏ các dòng giả lập còn trên màn hình)
	g_persist = (kind != SRC_SIM);
	g_nstu = db_load_students(g_stu, MAX_STUDENTS);
	stu_rebuild();
	g_last_msg[0] = 0;
	set_connected(true);
}

/* ---------------- Hộp thoại (cửa sổ popup + vòng lặp modal) ---------------- */

static HWND make_modal(const wchar_t *cls, const wchar_t *title, int cw, int chh, void *ctx){
	DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
	RECT r = {0, 0, S(cw), S(chh)};
	AdjustWindowRectEx(&r, style, FALSE, WS_EX_DLGMODALFRAME);
	int w = r.right - r.left, h = r.bottom - r.top;
	RECT m;
	GetWindowRect(g_main, &m);
	int x = m.left + ((m.right - m.left) - w) / 2, y = m.top + ((m.bottom - m.top) - h) / 2;
	return CreateWindowExW(WS_EX_DLGMODALFRAME, cls, title, style, x, y, w, h, g_main, NULL, g_inst, ctx);
}

static void run_modal(HWND dlg, volatile bool *done){
	EnableWindow(g_main, FALSE);
	ShowWindow(dlg, SW_SHOW);
	MSG msg;
	while(!*done){
		BOOL r = GetMessageW(&msg, NULL, 0, 0);
		if(r <= 0){
			PostQuitMessage((int)msg.wParam);
			break;
		}
		if(!IsDialogMessageW(dlg, &msg)){
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}
	EnableWindow(g_main, TRUE);
	DestroyWindow(dlg);
	SetForegroundWindow(g_main);
}

static void set_dbl(HWND dlg, int id, double v){
	wchar_t b[32];
	wfmt(b, 32, L"%g", v);
	SetDlgItemTextW(dlg, id, b);
}

static bool get_dbl(HWND dlg, int id, double *out){
	wchar_t b[64];
	GetDlgItemTextW(dlg, id, b, 64);
	for(wchar_t *p = b; *p; p++){
		if(*p == L',') *p = L'.';
	}
	wchar_t *end;
	double v = wcstod(b, &end);
	while(*end == L' ') end++;
	if(end == b || *end != 0){
		MessageBoxW(dlg, L"Giá trị số không hợp lệ.", APP_TITLE, MB_ICONWARNING);
		SetFocus(GetDlgItem(dlg, id));
		return false;
	}
	*out = v;
	return true;
}

/* ---- Hộp thoại cấu hình kênh ---- */

typedef struct{
	channel_t c;
	volatile bool done;
	int result; // 0 hủy, 1 lưu, 2 xóa kênh
}chan_dlg_t;

static LRESULT CALLBACK chan_dlg_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp){
	chan_dlg_t *d = (chan_dlg_t *)GetWindowLongPtrW(h, GWLP_USERDATA);

	switch(msg){
		case WM_CREATE:{
			d = (chan_dlg_t *)((CREATESTRUCTW *)lp)->lpCreateParams;
			SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)d);
			channel_t *c = &d->c;
			wchar_t b[192], pin[16];
			pin_text(c, pin, 16);
			wfmt(b, 192, L"Kênh #%d - STM32 khai báo: \"%hs\"\nDriver %ls · chân %ls · giá trị gửi lên x 10^%d",
			     c->ch_id, c->fw_name, drv_name(c->driver), pin, c->scale_exp);
			mk(h, 0, L"STATIC", b, 0, 12, 10, 400, 36, 0);

			mk(h, 0, L"STATIC", L"Tên hiển thị", SS_CENTERIMAGE, 12, 56, 115, 24, 0);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", c->name, WS_TABSTOP | ES_AUTOHSCROLL, 130, 56, 270, 24, IDC_D_NAME);
			mk(h, 0, L"STATIC", L"Đơn vị", SS_CENTERIMAGE, 12, 88, 115, 24, 0);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", c->unit, WS_TABSTOP | ES_AUTOHSCROLL, 130, 88, 100, 24, IDC_D_UNIT);
			mk(h, 0, L"STATIC", L"Màu đường", SS_CENTERIMAGE, 12, 120, 115, 24, 0);
			mk(h, WS_EX_CLIENTEDGE, L"STATIC", L"", 0, 130, 120, 60, 24, IDC_D_SWATCH);
			mk(h, 0, L"BUTTON", L"Chọn màu...", WS_TABSTOP, 198, 119, 100, 26, IDC_D_COLOR);

			mk(h, 0, L"STATIC", L"Hiệu chỉnh", SS_CENTERIMAGE, 12, 154, 115, 24, 0);
			mk(h, 0, L"STATIC", L"a =", SS_CENTERIMAGE, 130, 154, 28, 24, 0);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 160, 154, 80, 24, IDC_D_GAIN);
			mk(h, 0, L"STATIC", L"b =", SS_CENTERIMAGE, 254, 154, 28, 24, 0);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 284, 154, 80, 24, IDC_D_OFFSET);
			mk(h, 0, L"STATIC", L"Hiển thị = a × giá trị đo + b", 0, 130, 182, 270, 20, 0);

			mk(h, 0, L"BUTTON", L"Cảnh báo khi dưới", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 210, 150, 24, IDC_D_USELO);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 170, 210, 90, 24, IDC_D_LO);
			mk(h, 0, L"BUTTON", L"Cảnh báo khi trên", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 242, 150, 24, IDC_D_USEHI);
			mk(h, WS_EX_CLIENTEDGE, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 170, 242, 90, 24, IDC_D_HI);
			mk(h, 0, L"BUTTON", L"Hiện trên đồ thị", BS_AUTOCHECKBOX | WS_TABSTOP, 12, 276, 200, 24, IDC_D_VISIBLE);

			mk(h, 0, L"BUTTON", L"Xóa kênh", WS_TABSTOP, 12, 318, 90, 28, IDC_D_DELETE);
			mk(h, 0, L"BUTTON", L"Lưu", WS_TABSTOP | BS_DEFPUSHBUTTON, 214, 318, 90, 28, IDOK);
			mk(h, 0, L"BUTTON", L"Hủy", WS_TABSTOP, 310, 318, 90, 28, IDCANCEL);

			set_dbl(h, IDC_D_GAIN, c->gain);
			set_dbl(h, IDC_D_OFFSET, c->offset);
			set_dbl(h, IDC_D_LO, c->alarm_lo);
			set_dbl(h, IDC_D_HI, c->alarm_hi);
			CheckDlgButton(h, IDC_D_USELO, c->use_lo ? BST_CHECKED : BST_UNCHECKED);
			CheckDlgButton(h, IDC_D_USEHI, c->use_hi ? BST_CHECKED : BST_UNCHECKED);
			CheckDlgButton(h, IDC_D_VISIBLE, c->visible ? BST_CHECKED : BST_UNCHECKED);
			return 0;
		}

		case WM_CTLCOLORSTATIC:
			if((HWND)lp == GetDlgItem(h, IDC_D_SWATCH)){
				SetDCBrushColor((HDC)wp, d->c.color);
				return (LRESULT)GetStockObject(DC_BRUSH);
			}
			break;

		case WM_COMMAND:
			switch(LOWORD(wp)){
				case IDC_D_COLOR:{
					static COLORREF custom[16];
					CHOOSECOLORW cc = {0};
					cc.lStructSize = sizeof(cc);
					cc.hwndOwner = h;
					cc.rgbResult = d->c.color;
					cc.lpCustColors = custom;
					cc.Flags = CC_RGBINIT | CC_FULLOPEN;
					if(ChooseColorW(&cc)){
						d->c.color = cc.rgbResult;
						InvalidateRect(GetDlgItem(h, IDC_D_SWATCH), NULL, TRUE);
					}
					return 0;
				}

				case IDOK:{
					channel_t *c = &d->c;
					double gain, offset, lo, hi;
					if(!get_dbl(h, IDC_D_GAIN, &gain) || !get_dbl(h, IDC_D_OFFSET, &offset) ||
					   !get_dbl(h, IDC_D_LO, &lo) || !get_dbl(h, IDC_D_HI, &hi)){
						return 0;
					}
					GetDlgItemTextW(h, IDC_D_NAME, c->name, 32);
					if(c->name[0] == 0) MultiByteToWideChar(CP_ACP, 0, c->fw_name, -1, c->name, 32);
					GetDlgItemTextW(h, IDC_D_UNIT, c->unit, 16);
					c->gain = gain;
					c->offset = offset;
					c->alarm_lo = lo;
					c->alarm_hi = hi;
					c->use_lo = IsDlgButtonChecked(h, IDC_D_USELO) == BST_CHECKED;
					c->use_hi = IsDlgButtonChecked(h, IDC_D_USEHI) == BST_CHECKED;
					c->visible = IsDlgButtonChecked(h, IDC_D_VISIBLE) == BST_CHECKED;
					d->result = 1;
					d->done = true;
					return 0;
				}

				case IDC_D_DELETE:
					if(MessageBoxW(h, L"Xóa kênh khỏi bảng ánh xạ?\nDữ liệu đã lưu vẫn giữ. "
					                  L"Kênh sẽ tự xuất hiện lại nếu STM32 còn khai báo trong SENSOR_DESC.",
					               APP_TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES){
						d->result = 2;
						d->done = true;
					}
					return 0;

				case IDCANCEL:
					d->done = true;
					return 0;
			}
			break;

		case WM_CLOSE:
			d->done = true;
			return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static void open_channel_dialog(int slot){
	if(slot < 0 || slot >= MAX_CH || !g_ch[slot].used) return;

	chan_dlg_t d = {0};
	d.c = g_ch[slot];
	run_modal(make_modal(L"DaqChanDlg", L"Cấu hình kênh", 412, 358, &d), &d.done);

	channel_t *c = &g_ch[slot];
	if(d.result == 1){ // Chỉ chép phần ánh xạ, giữ giá trị runtime đã nhận trong lúc mở hộp thoại
		lstrcpynW(c->name, d.c.name, 32);
		lstrcpynW(c->unit, d.c.unit, 16);
		c->color = d.c.color;
		c->visible = d.c.visible;
		c->gain = d.c.gain;
		c->offset = d.c.offset;
		c->use_lo = d.c.use_lo;
		c->use_hi = d.c.use_hi;
		c->alarm_lo = d.c.alarm_lo;
		c->alarm_hi = d.c.alarm_hi;
		ch_eval(c);
		db_save_channel(c);
		list_update(slot);
		reload_chart(); // Đổi hệ số thì vẽ lại toàn bộ theo hệ số mới
	}else if(d.result == 2){
		db_delete_channel(c->ch_id);
		memset(c, 0, sizeof(*c));
		chart_sync(slot);
		list_rebuild();
		reload_chart();
	}
	update_status();
}

/* ---- Hộp thoại chọn khoảng lịch sử ---- */

typedef struct{
	long long from, to;
	volatile bool done;
	int result;
}hist_dlg_t;

static void hist_set(HWND h, int id, long long ms){
	SYSTEMTIME st;
	ts_to_local(ms, &st);
	SendMessageW(GetDlgItem(h, id), DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&st);
}

static long long hist_get(HWND h, int id){
	SYSTEMTIME st;
	SendMessageW(GetDlgItem(h, id), DTM_GETSYSTEMTIME, 0, (LPARAM)&st);
	return ts_from_local(&st);
}

static void hist_quick(hist_dlg_t *d, long long back_ms){
	d->to = ts_now_ms();
	d->from = d->to - back_ms;
	d->result = 1;
	d->done = true;
}

static LRESULT CALLBACK hist_dlg_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp){
	hist_dlg_t *d = (hist_dlg_t *)GetWindowLongPtrW(h, GWLP_USERDATA);

	switch(msg){
		case WM_CREATE:{
			d = (hist_dlg_t *)((CREATESTRUCTW *)lp)->lpCreateParams;
			SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)d);

			mk(h, 0, L"STATIC", L"Từ", SS_CENTERIMAGE, 12, 14, 50, 26, 0);
			HWND f = mk(h, 0, DATETIMEPICK_CLASSW, L"", WS_TABSTOP, 70, 14, 260, 26, IDC_H_FROM);
			mk(h, 0, L"STATIC", L"Đến", SS_CENTERIMAGE, 12, 48, 50, 26, 0);
			HWND t = mk(h, 0, DATETIMEPICK_CLASSW, L"", WS_TABSTOP, 70, 48, 260, 26, IDC_H_TO);
			SendMessageW(f, DTM_SETFORMATW, 0, (LPARAM)L"dd/MM/yyyy HH:mm:ss");
			SendMessageW(t, DTM_SETFORMATW, 0, (LPARAM)L"dd/MM/yyyy HH:mm:ss");
			hist_set(h, IDC_H_FROM, d->from);
			hist_set(h, IDC_H_TO, d->to);

			mk(h, 0, L"BUTTON", L"1 giờ qua", WS_TABSTOP, 12, 88, 102, 28, IDC_H_1H);
			mk(h, 0, L"BUTTON", L"24 giờ qua", WS_TABSTOP, 120, 88, 102, 28, IDC_H_24H);
			mk(h, 0, L"BUTTON", L"7 ngày qua", WS_TABSTOP, 228, 88, 102, 28, IDC_H_7D);
			mk(h, 0, L"BUTTON", L"Xem", WS_TABSTOP | BS_DEFPUSHBUTTON, 144, 134, 90, 28, IDOK);
			mk(h, 0, L"BUTTON", L"Hủy", WS_TABSTOP, 240, 134, 90, 28, IDCANCEL);
			return 0;
		}

		case WM_COMMAND:
			switch(LOWORD(wp)){
				case IDC_H_1H: hist_quick(d, 3600LL * 1000LL); return 0;
				case IDC_H_24H: hist_quick(d, 24LL * 3600LL * 1000LL); return 0;
				case IDC_H_7D: hist_quick(d, 7LL * 24LL * 3600LL * 1000LL); return 0;
				case IDOK:
					d->from = hist_get(h, IDC_H_FROM);
					d->to = hist_get(h, IDC_H_TO);
					if(d->from >= d->to){
						MessageBoxW(h, L"Thời điểm \"Từ\" phải trước \"Đến\".", APP_TITLE, MB_ICONWARNING);
						return 0;
					}
					d->result = 1;
					d->done = true;
					return 0;
				case IDCANCEL:
					d->done = true;
					return 0;
			}
			break;

		case WM_CLOSE:
			d->done = true;
			return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static void open_history_dialog(void){
	hist_dlg_t d = {0};
	if(g_realtime){
		d.to = ts_now_ms();
		d.from = d.to - 3600LL * 1000LL;
	}else{
		d.from = g_hist_from;
		d.to = g_hist_to;
	}
	run_modal(make_modal(L"DaqHistDlg", L"Xem lịch sử", 342, 176, &d), &d.done);

	if(d.result == 1){
		g_hist_from = d.from;
		g_hist_to = d.to;
		g_realtime = false;
		reload_chart();
	}
}

/* ---------------- Xuất CSV ---------------- */

typedef struct{
	FILE *f;
	unsigned rows;
}csv_ctx_t;

static void csv_row(long long ts, int ch_id, double v, int status, void *ctx){
	csv_ctx_t *x = (csv_ctx_t *)ctx;
	const channel_t *c = ch_find(ch_id);
	char name[96] = "", unit[48] = "";
	if(c != NULL){
		WideCharToMultiByte(CP_UTF8, 0, c->name, -1, name, sizeof(name), NULL, NULL);
		WideCharToMultiByte(CP_UTF8, 0, c->unit, -1, unit, sizeof(unit), NULL, NULL);
	}
	SYSTEMTIME st;
	ts_to_local(ts, &st);
	fprintf(x->f, "%04d-%02d-%02d %02d:%02d:%02d.%03d,%d,\"%s\",%.4f,\"%s\",%d\r\n",
	        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
	        ch_id, name, c != NULL ? disp(c, v) : v, unit, status);
	x->rows++;
}

// Xuất đúng khoảng thời gian đang xem trên đồ thị, giá trị đã áp hệ số a, b
static void export_csv(void){
	double x0, x1;
	chart_get_view(g_chart, &x0, &x1);

	SYSTEMTIME st;
	GetLocalTime(&st);
	wchar_t path[MAX_PATH];
	wfmt(path, MAX_PATH, L"daq_%04d%02d%02d_%02d%02d%02d.csv", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

	OPENFILENAMEW ofn = {0};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = g_main;
	ofn.lpstrFilter = L"CSV (*.csv)\0*.csv\0";
	ofn.lpstrFile = path;
	ofn.nMaxFile = MAX_PATH;
	ofn.lpstrDefExt = L"csv";
	ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
	if(!GetSaveFileNameW(&ofn)) return;

	FILE *f = _wfopen(path, L"wb");
	if(f == NULL){
		MessageBoxW(g_main, L"Không ghi được file (đang mở trong Excel?).", APP_TITLE, MB_ICONERROR);
		return;
	}
	fputs("\xEF\xBB\xBFtime,ch_id,name,value,unit,status\r\n", f); // BOM UTF-8 để Excel đọc đúng tiếng Việt
	csv_ctx_t x = {f, 0};
	db_query((long long)(x0 * 1000.0), (long long)(x1 * 1000.0), 0, false, csv_row, &x);
	fclose(f);

	wchar_t m[MAX_PATH + 96];
	wfmt(m, MAX_PATH + 96, L"Đã xuất %u dòng (khoảng đang xem trên đồ thị) ra:\n%ls", x.rows, path);
	MessageBoxW(g_main, m, APP_TITLE, MB_ICONINFORMATION);
}

/* ---------------- Cửa sổ chính ---------------- */

static void layout(void){
	RECT rc;
	GetClientRect(g_main, &rc);
	SendMessageW(g_status, WM_SIZE, 0, 0);
	RECT sr;
	GetWindowRect(g_status, &sr);
	int sh = sr.bottom - sr.top;

	int parts[5] = {S(290), S(450), S(570), S(870), -1};
	SendMessageW(g_status, SB_SETPARTS, 5, (LPARAM)parts);

	int top = S(42), list_h = S(176), gap = S(8);
	int chart_h = rc.bottom - top - list_h - sh - gap * 2;
	MoveWindow(g_chart, gap, top, rc.right - gap * 2, chart_h > 0 ? chart_h : 0, TRUE);

	// Dưới đồ thị: bảng kênh bên trái, bảng điểm danh BLE bên phải
	int stu_w = (rc.right * 36) / 100;
	if(stu_w < S(380)) stu_w = S(380);
	int list_w = rc.right - gap * 3 - stu_w;
	MoveWindow(g_list, gap, top + chart_h + gap, list_w, list_h, TRUE);
	MoveWindow(g_students, gap * 2 + list_w, top + chart_h + gap, stu_w, list_h, TRUE);
}

static void create_controls(HWND h){
	mk(h, 0, L"STATIC", L"Nguồn", SS_CENTERIMAGE, 8, 8, 42, 26, 0);
	g_src = mk(h, 0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 52, 8, 215, 200, IDC_SRC);
	SendMessageW(g_src, CB_ADDSTRING, 0, (LPARAM)L"Giả lập (không cần board)");
	SendMessageW(g_src, CB_ADDSTRING, 0, (LPARAM)L"COM - frame binary (PA2)");
	SendMessageW(g_src, CB_ADDSTRING, 0, (LPARAM)L"COM - text log (PA9)");
	SendMessageW(g_src, CB_SETCURSEL, 0, 0);

	mk(h, 0, L"STATIC", L"Cổng", SS_CENTERIMAGE, 275, 8, 34, 26, 0);
	g_port = mk(h, 0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 311, 8, 92, 200, IDC_PORT);
	g_scan = mk(h, 0, L"BUTTON", L"Quét", WS_TABSTOP, 407, 8, 52, 26, IDC_SCAN);
	g_connect = mk(h, 0, L"BUTTON", L"Kết nối", WS_TABSTOP, 463, 8, 85, 26, IDC_CONNECT);

	mk(h, 0, L"BUTTON", L"Kênh...", WS_TABSTOP, 572, 8, 75, 26, IDC_CHANNELS);
	mk(h, 0, L"BUTTON", L"Lịch sử...", WS_TABSTOP, 651, 8, 85, 26, IDC_HISTORY);
	mk(h, 0, L"BUTTON", L"Realtime", WS_TABSTOP, 740, 8, 80, 26, IDC_REALTIME);
	mk(h, 0, L"BUTTON", L"Xuất CSV...", WS_TABSTOP, 824, 8, 95, 26, IDC_CSV);
	mk(h, 0, L"BUTTON", L"Xóa điểm danh", WS_TABSTOP, 923, 8, 110, 26, IDC_CLEAR_STU);

	g_chart = mk(h, 0, CHART_CLASS, L"", 0, 0, 0, 10, 10, IDC_CHART);

	g_list = mk(h, WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP,
	            0, 0, 10, 10, IDC_LIST);
	SendMessageW(g_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
	             LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
	static const struct{ const wchar_t *title; int w; }COLS[] = {
		{L"Hiện / ID", 70}, {L"Tên", 95}, {L"Giá trị", 70}, {L"Đơn vị", 50}, {L"Chân", 45},
		{L"Driver", 65}, {L"Trạng thái", 140}, {L"Ngưỡng", 100}
	};
	for(int i = 0; i < (int)(sizeof(COLS) / sizeof(COLS[0])); i++){
		LVCOLUMNW col = {0};
		col.mask = LVCF_TEXT | LVCF_WIDTH;
		col.pszText = (LPWSTR)COLS[i].title;
		col.cx = S(COLS[i].w);
		SendMessageW(g_list, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&col);
	}

	g_students = mk(h, WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | WS_TABSTOP,
	                0, 0, 10, 10, IDC_STUDENTS);
	SendMessageW(g_students, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
	             LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
	static const struct{ const wchar_t *title; int w; }STU_COLS[] = {
		{L"MSSV", 80}, {L"Họ tên", 145}, {L"RSSI (dBm)", 75}, {L"Thời gian", 80}
	};
	for(int i = 0; i < (int)(sizeof(STU_COLS) / sizeof(STU_COLS[0])); i++){
		LVCOLUMNW col = {0};
		col.mask = LVCF_TEXT | LVCF_WIDTH;
		col.pszText = (LPWSTR)STU_COLS[i].title;
		col.cx = S(STU_COLS[i].w);
		SendMessageW(g_students, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&col);
	}

	g_status = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
	                           0, 0, 0, 0, h, (HMENU)(INT_PTR)IDC_STATUS, g_inst, NULL);
	SendMessageW(g_status, WM_SETFONT, (WPARAM)g_font, FALSE);
}

static LRESULT CALLBACK main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp){
	switch(msg){
		case WM_CREATE:
			g_main = h;
			create_controls(h);
			list_rebuild();
			stu_rebuild();
			reload_chart();
			scan_ports();
			set_connected(false);
			SetTimer(h, TIMER_REFRESH, 500, NULL);
			return 0;

		case WM_SIZE:
			layout();
			return 0;

		case WM_GETMINMAXINFO:{
			MINMAXINFO *mm = (MINMAXINFO *)lp;
			mm->ptMinTrackSize.x = S(1060);
			mm->ptMinTrackSize.y = S(560);
			return 0;
		}

		case WM_TIMER:
			if(g_realtime) InvalidateRect(g_chart, NULL, FALSE); // Trục thời gian trượt kể cả khi chưa có mẫu mới
			if(g_connected) src_stats(&g_frames_ok, &g_frames_err);
			update_status();
			return 0;

		case WM_APP_SRC:
			drain_events();
			return 0;

		case WM_COMMAND:
			switch(LOWORD(wp)){
				case IDC_SRC:
					if(HIWORD(wp) == CBN_SELCHANGE) set_connected(false);
					return 0;
				case IDC_SCAN: scan_ports(); return 0;
				case IDC_CONNECT: do_connect(); return 0;
				case IDC_CHANNELS:{
					int item = (int)SendMessageW(g_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
					int slot = list_slot(item >= 0 ? item : 0);
					if(slot < 0){
						MessageBoxW(h, L"Chưa có kênh nào. Kết nối nguồn dữ liệu để STM32 gửi SENSOR_DESC.",
						            APP_TITLE, MB_ICONINFORMATION);
					}else{
						open_channel_dialog(slot);
					}
					return 0;
				}
				case IDC_HISTORY: open_history_dialog(); return 0;
				case IDC_REALTIME:
					if(!g_realtime){
						g_realtime = true;
						reload_chart();
					}
					return 0;
				case IDC_CSV: export_csv(); return 0;
				case IDC_CLEAR_STU:
					if(MessageBoxW(h, L"Xóa toàn bộ danh sách điểm danh BLE?\nDữ liệu cảm biến và kênh RSSI không bị xóa.",
					               APP_TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES){
						db_clear_students();
						g_nstu = 0;
						stu_rebuild();
					}
					return 0;
			}
			break;

		case WM_NOTIFY:{
			NMHDR *nm = (NMHDR *)lp;
			if(nm->hwndFrom != g_list) break;

			if(nm->code == NM_CUSTOMDRAW){
				return list_customdraw((NMLVCUSTOMDRAW *)lp);
			}
			if(nm->code == LVN_ITEMCHANGED && !g_list_guard){ // Bấm ô tích = ẩn/hiện đường trên đồ thị
				NMLISTVIEW *lv = (NMLISTVIEW *)lp;
				if((lv->uChanged & LVIF_STATE) && ((lv->uNewState ^ lv->uOldState) & LVIS_STATEIMAGEMASK)){
					int slot = list_slot(lv->iItem);
					bool vis = ((lv->uNewState & LVIS_STATEIMAGEMASK) >> 12) == 2;
					if(slot >= 0 && g_ch[slot].used && g_ch[slot].visible != vis){
						g_ch[slot].visible = vis;
						db_save_channel(&g_ch[slot]);
						chart_sync(slot);
					}
				}
			}
			if(nm->code == NM_DBLCLK){
				NMITEMACTIVATE *ia = (NMITEMACTIVATE *)lp;
				if(ia->iItem >= 0) open_channel_dialog(list_slot(ia->iItem));
			}
			return 0;
		}

		case WM_DESTROY:
			KillTimer(h, TIMER_REFRESH);
			src_stop();
			PostQuitMessage(0);
			return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static void register_class(const wchar_t *name, WNDPROC proc){
	WNDCLASSW wc = {0};
	wc.lpfnWndProc = proc;
	wc.hInstance = g_inst;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = name;
	RegisterClassW(&wc);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show){
	(void)prev;
	(void)cmd;
	g_inst = inst;

	INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_DATE_CLASSES | ICC_STANDARD_CLASSES};
	InitCommonControlsEx(&icc);

	HDC sdc = GetDC(NULL);
	g_dpi = GetDeviceCaps(sdc, LOGPIXELSY);
	ReleaseDC(NULL, sdc);
	g_font = CreateFontW(-MulDiv(9, g_dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
	                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

	// DB nằm cạnh file .exe
	GetModuleFileNameW(NULL, g_db_path, MAX_PATH);
	wchar_t *slash = wcsrchr(g_db_path, L'\\');
	if(slash != NULL) slash[1] = 0;
	wcsncat(g_db_path, L"daq_history.db", MAX_PATH - wcslen(g_db_path) - 1);
	if(!db_open(g_db_path)){
		MessageBoxW(NULL, L"Không mở được cơ sở dữ liệu daq_history.db.", APP_TITLE, MB_ICONERROR);
		return 1;
	}
	db_load_channels(g_ch, MAX_CH);
	g_nstu = db_load_students(g_stu, MAX_STUDENTS);

	register_class(L"DaqViewerMain", main_proc);
	register_class(L"DaqChanDlg", chan_dlg_proc);
	register_class(L"DaqHistDlg", hist_dlg_proc);
	chart_register(inst);

	HWND h = CreateWindowExW(0, L"DaqViewerMain", APP_TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
	                         CW_USEDEFAULT, CW_USEDEFAULT, S(1180), S(740), NULL, NULL, inst, NULL);
	if(h == NULL) return 1;
	ShowWindow(h, show);
	UpdateWindow(h);

	MSG msg;
	while(GetMessageW(&msg, NULL, 0, 0) > 0){
		// Lăn chuột luôn gửi cho control có focus: chuyển cho đồ thị nếu con trỏ đang nằm trên đồ thị
		if(msg.message == WM_MOUSEWHEEL){
			POINT pt = {GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam)};
			if(WindowFromPoint(pt) == g_chart) msg.hwnd = g_chart;
		}
		if(!IsDialogMessageW(h, &msg)){
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}

	db_close();
	DeleteObject(g_font);
	return (int)msg.wParam;
}
