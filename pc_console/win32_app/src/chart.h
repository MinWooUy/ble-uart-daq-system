#ifndef CHART_H
#define CHART_H

#include "app.h"

// Control đồ thị tự vẽ bằng GDI: nhiều đường, trục thời gian, lưới, chú thích, con trỏ đọc giá trị.
// Realtime: cửa sổ trượt theo giờ hiện tại, lăn chuột đổi độ rộng.
// Lịch sử: kéo chuột để dời, lăn chuột zoom quanh con trỏ, nhấp đúp xem toàn bộ.
#define CHART_CLASS L"DaqChart"

void chart_register(HINSTANCE inst);
void chart_clear(HWND h);
void chart_set_series(HWND h, int idx, const wchar_t *name, const wchar_t *unit, COLORREF color, bool visible);
void chart_add(HWND h, int idx, double t_sec, double v);
void chart_set_realtime(HWND h);
void chart_fit(HWND h, double x0, double x1);
void chart_set_gap(HWND h, double gap_sec);
void chart_get_view(HWND h, double *x0, double *x1);

#endif /* CHART_H */
