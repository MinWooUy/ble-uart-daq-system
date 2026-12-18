/*
 * chart.c - Đồ thị nhiều đường vẽ bằng GDI, vẽ vào bitmap nhớ rồi BitBlt (không nháy).
 * Nhiều điểm rơi vào cùng 1 cột pixel thì chỉ vẽ min/max/đầu/cuối của cột đó.
 */

#include "chart.h" // windows.h phải đứng trước windowsx.h
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windowsx.h>

#define MAX_POINTS 50000   // Mỗi đường giữ tối đa 50000 điểm, đầy thì bỏ nửa cũ
#define SPAN_MIN 10.0
#define SPAN_MAX 3600.0
#define SPAN_DEFAULT 600.0

typedef struct{ double t, v; }pt_t;

typedef struct{
	pt_t *p;
	int n, cap;
	COLORREF color;
	wchar_t name[32], unit[16];
	bool visible;
}series_t;

typedef struct{
	series_t s[MAX_CH];
	bool realtime;
	double span;               // Realtime: độ rộng cửa sổ (giây)
	double x0, x1;             // Lịch sử: vùng đang xem
	double fit_x0, fit_x1;     // Lịch sử: vùng đã nạp, nhấp đúp để về
	double gap;                // Hai điểm cách nhau hơn gap giây thì ngắt nét
	bool hover, tracking;
	int mx, my;
	bool drag;
	int drag_px;
	double drag_x0, drag_x1;
	HFONT font;
	RECT plot;
}chart_t;

typedef struct{
	RECT p;
	double x0, x1, y0, y1;
}map_t;

static chart_t *get(HWND h){
	return (chart_t *)GetWindowLongPtrW(h, GWLP_USERDATA);
}

static int clampi(double v){
	if(v < -30000.0) return -30000;
	if(v > 30000.0) return 30000;
	return (int)lround(v);
}

static int px_x(const map_t *m, double t){
	return clampi(m->p.left + (t - m->x0) / (m->x1 - m->x0) * (m->p.right - m->p.left));
}

static int px_y(const map_t *m, double v){
	return clampi(m->p.bottom - (v - m->y0) / (m->y1 - m->y0) * (m->p.bottom - m->p.top));
}

static void view(const chart_t *c, double *x0, double *x1){
	if(c->realtime){
		*x1 = (double)ts_now_ms() / 1000.0;
		*x0 = *x1 - c->span;
	}else{
		*x0 = c->x0;
		*x1 = c->x1;
	}
}

// Chỉ số điểm đầu tiên có t >= x (điểm đã sắp theo thời gian)
static int lower_idx(const series_t *s, double x){
	int lo = 0, hi = s->n;
	while(lo < hi){
		int mid = (lo + hi) / 2;
		if(s->p[mid].t < x) lo = mid + 1; else hi = mid;
	}
	return lo;
}

static double nice_step(double raw){
	double e = pow(10.0, floor(log10(raw)));
	double f = raw / e;
	return (f <= 1.0 ? 1.0 : f <= 2.0 ? 2.0 : f <= 5.0 ? 5.0 : 10.0) * e;
}

static int step_decimals(double step){
	if(step >= 1.0) return 0;
	int d = (int)ceil(-log10(step) - 1e-9);
	return d > 4 ? 4 : d;
}

// Lệch múi giờ (giây) để vạch chia thời gian rơi đúng phút/giờ chẵn theo giờ máy
static double tz_offset(void){
	long long now = ts_now_ms();
	SYSTEMTIME st;
	ts_to_local(now, &st);
	FILETIME ft;
	SystemTimeToFileTime(&st, &ft);
	ULARGE_INTEGER u;
	u.LowPart = ft.dwLowDateTime;
	u.HighPart = ft.dwHighDateTime;
	long long local_ms = (long long)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
	return (double)((local_ms - now) / 1000LL);
}

static void fmt_time(double t, double step, double span, wchar_t *buf, int n){
	SYSTEMTIME st;
	ts_to_local((long long)(t * 1000.0), &st);
	if(span > 2.0 * 86400.0){
		_snwprintf(buf, n, L"%02d/%02d %02d:%02d", st.wDay, st.wMonth, st.wHour, st.wMinute);
	}else if(step >= 60.0){
		_snwprintf(buf, n, L"%02d:%02d", st.wHour, st.wMinute);
	}else{
		_snwprintf(buf, n, L"%02d:%02d:%02d", st.wHour, st.wMinute, st.wSecond);
	}
	buf[n - 1] = 0;
}

static void fmt_span(double span, wchar_t *buf, int n){
	if(span < 120.0) _snwprintf(buf, n, L"%.0f giây", span);
	else if(span < 7200.0) _snwprintf(buf, n, L"%.0f phút", span / 60.0);
	else _snwprintf(buf, n, L"%.1f giờ", span / 3600.0);
	buf[n - 1] = 0;
}

static void text_at(HDC dc, int x, int y, const wchar_t *s, UINT align){
	SetTextAlign(dc, align);
	TextOutW(dc, x, y, s, (int)wcslen(s));
}

static void line(HDC dc, int x0, int y0, int x1, int y1){
	MoveToEx(dc, x0, y0, NULL);
	LineTo(dc, x1, y1);
}

static void draw_poly(HDC dc, POINT *pts, int n){
	if(n >= 2){
		Polyline(dc, pts, n);
	}else if(n == 1){
		Ellipse(dc, pts[0].x - 2, pts[0].y - 2, pts[0].x + 3, pts[0].y + 3);
	}
}

static void draw_series(HDC dc, const chart_t *c, const series_t *s, const map_t *m){
	int i0 = lower_idx(s, m->x0) - 1;
	int i1 = lower_idx(s, m->x1);
	if(i0 < 0) i0 = 0;
	if(i1 > s->n - 1) i1 = s->n - 1;
	if(i1 < i0) return;

	int cap = 4 * (m->p.right - m->p.left + 8);
	POINT *buf = malloc(sizeof(POINT) * (size_t)cap);
	if(buf == NULL) return;

	int n = 0, cur = INT_MIN, first = 0, lo = 0, hi = 0, last = 0, cnt = 0;
	double prev_t = 0.0;

#define FLUSH_COL() do{ \
		if(cur != INT_MIN){ \
			if(n + 4 > cap){ draw_poly(dc, buf, n); buf[0] = buf[n - 1]; n = 1; } \
			buf[n++] = (POINT){cur, first}; \
			if(cnt > 1){ buf[n++] = (POINT){cur, lo}; buf[n++] = (POINT){cur, hi}; buf[n++] = (POINT){cur, last}; } \
		} \
	}while(0)

	for(int i = i0; i <= i1; i++){
		const pt_t *p = &s->p[i];
		int x = px_x(m, p->t), y = px_y(m, p->v);

		if(i > i0 && p->t - prev_t > c->gap){ // Mất dữ liệu quá lâu: ngắt nét
			FLUSH_COL();
			draw_poly(dc, buf, n);
			n = 0;
			cur = INT_MIN;
		}
		if(x != cur){
			FLUSH_COL();
			cur = x;
			first = lo = hi = last = y;
			cnt = 1;
		}else{
			if(y < lo) lo = y;
			if(y > hi) hi = y;
			last = y;
			cnt++;
		}
		prev_t = p->t;
	}
	FLUSH_COL();
	draw_poly(dc, buf, n);
#undef FLUSH_COL

	free(buf);
}

static void paint(chart_t *c, HDC dc, RECT rc){
	HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
	FillRect(dc, &rc, bg);
	DeleteObject(bg);

	HGDIOBJ old_font = SelectObject(dc, c->font ? (HGDIOBJ)c->font : GetStockObject(DEFAULT_GUI_FONT));
	SetBkMode(dc, TRANSPARENT);
	TEXTMETRICW tm;
	GetTextMetricsW(dc, &tm);
	int lh = tm.tmHeight, cw = tm.tmAveCharWidth;

	map_t m;
	m.p = (RECT){rc.left + cw * 9, rc.top + lh * 2, rc.right - cw * 3, rc.bottom - lh - 10};
	c->plot = m.p;
	if(m.p.right - m.p.left < 60 || m.p.bottom - m.p.top < 40){
		SelectObject(dc, old_font);
		return;
	}
	view(c, &m.x0, &m.x1);

	// Trục Y tự co giãn theo các đường đang hiện trong vùng xem
	double y0 = 1e300, y1 = -1e300;
	for(int k = 0; k < MAX_CH; k++){
		const series_t *s = &c->s[k];
		if(!s->visible || s->n == 0) continue;
		int i0 = lower_idx(s, m.x0), i1 = lower_idx(s, m.x1);
		for(int i = i0; i < i1 && i < s->n; i++){
			if(s->p[i].v < y0) y0 = s->p[i].v;
			if(s->p[i].v > y1) y1 = s->p[i].v;
		}
	}
	if(y0 > y1){ y0 = 0.0; y1 = 1.0; }
	if(y1 - y0 < 1e-6){ y0 -= 1.0; y1 += 1.0; }
	double pad = (y1 - y0) * 0.08;
	y0 -= pad;
	y1 += pad;
	int y_ticks = (m.p.bottom - m.p.top) / (lh * 3);
	double ys = nice_step((y1 - y0) / (y_ticks < 2 ? 2 : y_ticks));
	m.y0 = floor(y0 / ys) * ys;
	m.y1 = ceil(y1 / ys) * ys;

	HPEN grid_pen = CreatePen(PS_SOLID, 1, RGB(232, 232, 232));
	HPEN axis_pen = CreatePen(PS_SOLID, 1, RGB(150, 150, 150));
	HGDIOBJ old_pen = SelectObject(dc, grid_pen);
	SetTextColor(dc, RGB(90, 90, 90));
	wchar_t buf[96];

	int dec = step_decimals(ys);
	for(double y = m.y0; y <= m.y1 + ys * 0.5; y += ys){
		int py = px_y(&m, y);
		line(dc, m.p.left, py, m.p.right, py);
		_snwprintf(buf, 96, L"%.*f", dec, fabs(y) < ys * 1e-6 ? 0.0 : y);
		buf[95] = 0;
		text_at(dc, m.p.left - cw, py - lh / 2, buf, TA_RIGHT | TA_TOP);
	}

	// Trục thời gian: chọn bước sao cho nhãn không chồng nhau, vạch rơi đúng mốc giờ máy
	static const double STEPS[] = {1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200,
	                               10800, 21600, 43200, 86400, 172800, 604800};
	double span = m.x1 - m.x0;
	int x_ticks = (m.p.right - m.p.left) / (cw * 12);
	double xs = STEPS[sizeof(STEPS) / sizeof(STEPS[0]) - 1];
	for(size_t i = 0; i < sizeof(STEPS) / sizeof(STEPS[0]); i++){
		if(STEPS[i] >= span / (x_ticks < 2 ? 2 : x_ticks)){ xs = STEPS[i]; break; }
	}
	double tzo = tz_offset();
	for(double t = ceil((m.x0 + tzo) / xs) * xs - tzo; t <= m.x1; t += xs){
		int px = px_x(&m, t);
		line(dc, px, m.p.top, px, m.p.bottom);
		fmt_time(t, xs, span, buf, 96);
		text_at(dc, px, m.p.bottom + 4, buf, TA_CENTER | TA_TOP);
	}

	SelectObject(dc, axis_pen);
	SelectObject(dc, GetStockObject(NULL_BRUSH));
	Rectangle(dc, m.p.left, m.p.top, m.p.right + 1, m.p.bottom + 1);

	// Các đường dữ liệu, cắt trong vùng vẽ
	IntersectClipRect(dc, m.p.left, m.p.top, m.p.right + 1, m.p.bottom + 1);
	for(int k = 0; k < MAX_CH; k++){
		const series_t *s = &c->s[k];
		if(!s->visible || s->n == 0) continue;
		HPEN pen = CreatePen(PS_SOLID, 2, s->color);
		HBRUSH br = CreateSolidBrush(s->color);
		SelectObject(dc, pen);
		SelectObject(dc, br);
		draw_series(dc, c, s, &m);
		SelectObject(dc, axis_pen);
		SelectObject(dc, GetStockObject(NULL_BRUSH));
		DeleteObject(pen);
		DeleteObject(br);
	}
	SelectClipRgn(dc, NULL);

	// Dòng trên cùng: chú thích bên trái, chế độ xem bên phải
	int lx = m.p.left, ly = rc.top + lh / 2;
	for(int k = 0; k < MAX_CH; k++){
		const series_t *s = &c->s[k];
		if(!s->visible) continue;
		HBRUSH br = CreateSolidBrush(s->color);
		RECT sw = {lx, ly + lh / 2 - 2, lx + cw * 3, ly + lh / 2 + 2};
		FillRect(dc, &sw, br);
		DeleteObject(br);
		lx += cw * 3 + cw;
		SetTextColor(dc, RGB(40, 40, 40));
		if(s->unit[0]) _snwprintf(buf, 96, L"%ls (%ls)", s->name, s->unit);
		else _snwprintf(buf, 96, L"%ls", s->name);
		buf[95] = 0;
		text_at(dc, lx, ly, buf, TA_LEFT | TA_TOP);
		SIZE sz;
		GetTextExtentPoint32W(dc, buf, (int)wcslen(buf), &sz);
		lx += sz.cx + cw * 3;
	}

	wchar_t a[32], b[32], sp[32];
	SetTextColor(dc, RGB(110, 110, 110));
	if(c->realtime){
		fmt_span(c->span, sp, 32);
		_snwprintf(buf, 96, L"Realtime · %ls (lăn chuột: zoom)", sp);
	}else{
		fmt_time(m.x0, 1.0, 3.0 * 86400.0, a, 32);
		fmt_time(m.x1, 1.0, 3.0 * 86400.0, b, 32);
		_snwprintf(buf, 96, L"Lịch sử %ls → %ls (kéo/lăn chuột, nhấp đúp: toàn bộ)", a, b);
	}
	buf[95] = 0;
	text_at(dc, m.p.right, ly, buf, TA_RIGHT | TA_TOP);

	// Con trỏ: đường dọc + giá trị gần nhất của từng đường
	if(c->hover && !c->drag && c->mx >= m.p.left && c->mx <= m.p.right && c->my >= m.p.top && c->my <= m.p.bottom){
		double t = m.x0 + (double)(c->mx - m.p.left) / (m.p.right - m.p.left) * span;
		double tol = span * 0.03;
		HPEN dot = CreatePen(PS_DOT, 1, RGB(120, 120, 120));
		SelectObject(dc, dot);
		line(dc, c->mx, m.p.top, c->mx, m.p.bottom);

		wchar_t rows[MAX_CH + 1][96];
		COLORREF colors[MAX_CH + 1];
		int nrow = 0;
		fmt_time(t, 1.0, span, rows[nrow], 96);
		colors[nrow++] = RGB(40, 40, 40);

		for(int k = 0; k < MAX_CH; k++){
			const series_t *s = &c->s[k];
			if(!s->visible || s->n == 0) continue;
			int i = lower_idx(s, t);
			if(i >= s->n || (i > 0 && t - s->p[i - 1].t < s->p[i].t - t)) i--;
			if(i < 0 || fabs(s->p[i].t - t) > tol) continue;

			HBRUSH br = CreateSolidBrush(s->color);
			SelectObject(dc, br);
			int px = px_x(&m, s->p[i].t), py = px_y(&m, s->p[i].v);
			Ellipse(dc, px - 4, py - 4, px + 5, py + 5);
			SelectObject(dc, GetStockObject(NULL_BRUSH));
			DeleteObject(br);

			_snwprintf(rows[nrow], 96, L"%ls: %.2f %ls", s->name, s->p[i].v, s->unit);
			rows[nrow][95] = 0;
			colors[nrow++] = s->color;
		}

		int bw = 0;
		for(int i = 0; i < nrow; i++){
			SIZE sz;
			GetTextExtentPoint32W(dc, rows[i], (int)wcslen(rows[i]), &sz);
			if(sz.cx > bw) bw = sz.cx;
		}
		bw += cw * 3;
		int bh = nrow * lh + 8;
		int bx = c->mx + 12, by = c->my + 12;
		if(bx + bw > m.p.right) bx = c->mx - 12 - bw;
		if(by + bh > m.p.bottom) by = m.p.bottom - bh;

		SelectObject(dc, axis_pen);
		HBRUSH tip = CreateSolidBrush(RGB(255, 255, 245));
		SelectObject(dc, tip);
		Rectangle(dc, bx, by, bx + bw, by + bh);
		SelectObject(dc, GetStockObject(NULL_BRUSH));
		DeleteObject(tip);
		for(int i = 0; i < nrow; i++){
			SetTextColor(dc, colors[i]);
			text_at(dc, bx + cw, by + 4 + i * lh, rows[i], TA_LEFT | TA_TOP);
		}
		DeleteObject(dot);
	}

	SelectObject(dc, old_pen);
	SelectObject(dc, old_font);
	DeleteObject(grid_pen);
	DeleteObject(axis_pen);
}

static LRESULT CALLBACK chart_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp){
	chart_t *c = get(h);

	switch(msg){
		case WM_NCCREATE:{
			chart_t *n = calloc(1, sizeof(*n));
			if(n == NULL) return FALSE;
			n->realtime = true;
			n->span = SPAN_DEFAULT;
			n->gap = 15.0;
			SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)n);
			break;
		}

		case WM_NCDESTROY:
			if(c != NULL){
				for(int i = 0; i < MAX_CH; i++) free(c->s[i].p);
				free(c);
				SetWindowLongPtrW(h, GWLP_USERDATA, 0);
			}
			break;

		case WM_SETFONT:
			c->font = (HFONT)wp;
			if(LOWORD(lp)) InvalidateRect(h, NULL, FALSE);
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_PAINT:{
			PAINTSTRUCT ps;
			HDC dc = BeginPaint(h, &ps);
			RECT rc;
			GetClientRect(h, &rc);
			if(rc.right > 0 && rc.bottom > 0){
				HDC mem = CreateCompatibleDC(dc);
				HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
				HGDIOBJ old = SelectObject(mem, bmp);
				paint(c, mem, rc);
				BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
				SelectObject(mem, old);
				DeleteObject(bmp);
				DeleteDC(mem);
			}
			EndPaint(h, &ps);
			return 0;
		}

		case WM_MOUSEMOVE:
			c->mx = GET_X_LPARAM(lp);
			c->my = GET_Y_LPARAM(lp);
			c->hover = true;
			if(!c->tracking){
				TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, h, 0};
				TrackMouseEvent(&tme);
				c->tracking = true;
			}
			if(c->drag){
				double w = (double)(c->plot.right - c->plot.left);
				double dx = (c->mx - c->drag_px) / (w > 1.0 ? w : 1.0) * (c->drag_x1 - c->drag_x0);
				c->x0 = c->drag_x0 - dx;
				c->x1 = c->drag_x1 - dx;
			}
			InvalidateRect(h, NULL, FALSE);
			return 0;

		case WM_MOUSELEAVE:
			c->hover = false;
			c->tracking = false;
			InvalidateRect(h, NULL, FALSE);
			return 0;

		case WM_LBUTTONDOWN:
			if(!c->realtime){
				c->drag = true;
				c->drag_px = GET_X_LPARAM(lp);
				c->drag_x0 = c->x0;
				c->drag_x1 = c->x1;
				SetCapture(h);
			}
			return 0;

		case WM_LBUTTONUP:
			if(c->drag){
				c->drag = false;
				ReleaseCapture();
				InvalidateRect(h, NULL, FALSE);
			}
			return 0;

		case WM_LBUTTONDBLCLK:
			if(c->realtime){
				c->span = SPAN_DEFAULT;
			}else{
				c->x0 = c->fit_x0;
				c->x1 = c->fit_x1;
			}
			InvalidateRect(h, NULL, FALSE);
			return 0;

		case WM_MOUSEWHEEL:{
			double f = (GET_WHEEL_DELTA_WPARAM(wp) > 0) ? 0.8 : 1.25;
			if(c->realtime){
				c->span *= f;
				if(c->span < SPAN_MIN) c->span = SPAN_MIN;
				if(c->span > SPAN_MAX) c->span = SPAN_MAX;
			}else{
				POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
				ScreenToClient(h, &pt);
				double w = (double)(c->plot.right - c->plot.left);
				double r = (pt.x - c->plot.left) / (w > 1.0 ? w : 1.0);
				if(r < 0.0) r = 0.0;
				if(r > 1.0) r = 1.0;
				double t = c->x0 + r * (c->x1 - c->x0);
				double nw = (c->x1 - c->x0) * f;
				if(nw < SPAN_MIN) nw = SPAN_MIN;
				c->x0 = t - r * nw;
				c->x1 = c->x0 + nw;
			}
			InvalidateRect(h, NULL, FALSE);
			return 0;
		}
	}
	return DefWindowProcW(h, msg, wp, lp);
}

void chart_register(HINSTANCE inst){
	WNDCLASSW wc = {0};
	wc.style = CS_DBLCLKS;
	wc.lpfnWndProc = chart_proc;
	wc.hInstance = inst;
	wc.hCursor = LoadCursor(NULL, IDC_CROSS);
	wc.lpszClassName = CHART_CLASS;
	RegisterClassW(&wc);
}

void chart_clear(HWND h){
	chart_t *c = get(h);
	for(int i = 0; i < MAX_CH; i++) c->s[i].n = 0;
	InvalidateRect(h, NULL, FALSE);
}

void chart_set_series(HWND h, int idx, const wchar_t *name, const wchar_t *unit, COLORREF color, bool visible){
	chart_t *c = get(h);
	if(idx < 0 || idx >= MAX_CH) return;
	series_t *s = &c->s[idx];
	lstrcpynW(s->name, name, 32);
	lstrcpynW(s->unit, unit, 16);
	s->color = color;
	s->visible = visible;
	InvalidateRect(h, NULL, FALSE);
}

void chart_add(HWND h, int idx, double t_sec, double v){
	chart_t *c = get(h);
	if(idx < 0 || idx >= MAX_CH) return;
	series_t *s = &c->s[idx];

	if(s->n == s->cap){
		if(s->cap >= MAX_POINTS){
			int keep = s->n / 2;
			memmove(s->p, s->p + (s->n - keep), sizeof(pt_t) * (size_t)keep);
			s->n = keep;
		}else{
			int nc = s->cap ? s->cap * 2 : 1024;
			if(nc > MAX_POINTS) nc = MAX_POINTS;
			pt_t *np = realloc(s->p, sizeof(pt_t) * (size_t)nc);
			if(np == NULL) return;
			s->p = np;
			s->cap = nc;
		}
	}
	s->p[s->n++] = (pt_t){t_sec, v};
	InvalidateRect(h, NULL, FALSE);
}

void chart_set_realtime(HWND h){
	chart_t *c = get(h);
	c->realtime = true;
	c->drag = false;
	InvalidateRect(h, NULL, FALSE);
}

void chart_fit(HWND h, double x0, double x1){
	chart_t *c = get(h);
	c->realtime = false;
	c->x0 = c->fit_x0 = x0;
	c->x1 = c->fit_x1 = (x1 > x0) ? x1 : x0 + 1.0;
	InvalidateRect(h, NULL, FALSE);
}

void chart_set_gap(HWND h, double gap_sec){
	get(h)->gap = gap_sec;
}

void chart_get_view(HWND h, double *x0, double *x1){
	view(get(h), x0, x1);
}
