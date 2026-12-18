#ifndef DB_H
#define DB_H

#include "app.h"

// samples lưu giá trị vật lý (đã nhân 10^scale_exp, CHƯA áp gain/offset) để đổi hệ số không làm sai lịch sử
typedef void (*db_sample_cb)(long long ts, int ch_id, double value, int status, void *ctx);

bool db_open(const wchar_t *path);
void db_close(void);
void db_begin(void);
void db_commit(void);

int db_load_channels(channel_t *ch, int max);
bool db_save_channel(const channel_t *c);
bool db_delete_channel(int ch_id);

int db_load_students(student_t *s, int max);
bool db_save_student(const student_t *s);
bool db_clear_students(void);

bool db_insert_sample(long long ts, int ch_id, double value, int status);
// bucket_ms > 0: gộp trung bình theo khoảng (xem lịch sử dài). ok_only: bỏ mẫu status != 0.
int db_query(long long from, long long to, long long bucket_ms, bool ok_only, db_sample_cb cb, void *ctx);

#endif /* DB_H */
