/*
 * db.c - Lưu trữ SQLite (amalgamation): bảng ánh xạ kênh + mẫu đo.
 */

#include <string.h>
#include "db.h"
#include "sqlite3.h"

static sqlite3 *db = NULL;
static sqlite3_stmt *st_insert = NULL;

static bool exec(const char *sql){
	return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

bool db_open(const wchar_t *path){
	if(sqlite3_open16(path, &db) != SQLITE_OK){
		sqlite3_close(db);
		db = NULL;
		return false;
	}
	exec("PRAGMA journal_mode=WAL;");
	exec("PRAGMA synchronous=NORMAL;");

	bool ok = exec("CREATE TABLE IF NOT EXISTS channels("
	               "ch_id INTEGER PRIMARY KEY, fw_name TEXT, driver INT, pin INT, quantity INT, scale_exp INT,"
	               "name TEXT, unit TEXT, color INT, visible INT, gain REAL, offset REAL,"
	               "use_lo INT, alarm_lo REAL, use_hi INT, alarm_hi REAL);")
	       && exec("CREATE TABLE IF NOT EXISTS samples("
	               "ts INTEGER NOT NULL, ch_id INTEGER NOT NULL, value REAL, status INTEGER);")
	       && exec("CREATE INDEX IF NOT EXISTS idx_samples_ts ON samples(ts);")
	       && exec("CREATE TABLE IF NOT EXISTS students("
	               "mssv TEXT PRIMARY KEY, name TEXT, rssi INT, first_seen INTEGER, last_seen INTEGER, count INT);");

	return ok && sqlite3_prepare_v2(db, "INSERT INTO samples(ts, ch_id, value, status) VALUES(?, ?, ?, ?);",
	                                -1, &st_insert, NULL) == SQLITE_OK;
}

void db_close(void){
	sqlite3_finalize(st_insert);
	sqlite3_close(db);
	st_insert = NULL;
	db = NULL;
}

void db_begin(void){ exec("BEGIN;"); }
void db_commit(void){ exec("COMMIT;"); }

int db_load_channels(channel_t *ch, int max){
	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, "SELECT ch_id, fw_name, driver, pin, quantity, scale_exp, name, unit, color, visible,"
	                          " gain, offset, use_lo, alarm_lo, use_hi, alarm_hi FROM channels ORDER BY ch_id;",
	                      -1, &st, NULL) != SQLITE_OK){
		return 0;
	}

	int n = 0;
	while(n < max && sqlite3_step(st) == SQLITE_ROW){
		channel_t *c = &ch[n++];
		memset(c, 0, sizeof(*c));
		c->used = true;
		c->ch_id = sqlite3_column_int(st, 0);
		const char *fw = (const char *)sqlite3_column_text(st, 1);
		lstrcpynA(c->fw_name, fw ? fw : "", sizeof(c->fw_name));
		c->driver = sqlite3_column_int(st, 2);
		c->pin = sqlite3_column_int(st, 3);
		c->quantity = sqlite3_column_int(st, 4);
		c->scale_exp = sqlite3_column_int(st, 5);
		const wchar_t *name = (const wchar_t *)sqlite3_column_text16(st, 6);
		lstrcpynW(c->name, name ? name : L"", 32);
		const wchar_t *unit = (const wchar_t *)sqlite3_column_text16(st, 7);
		lstrcpynW(c->unit, unit ? unit : L"", 16);
		c->color = (COLORREF)sqlite3_column_int(st, 8);
		c->visible = sqlite3_column_int(st, 9) != 0;
		c->gain = sqlite3_column_double(st, 10);
		c->offset = sqlite3_column_double(st, 11);
		c->use_lo = sqlite3_column_int(st, 12) != 0;
		c->alarm_lo = sqlite3_column_double(st, 13);
		c->use_hi = sqlite3_column_int(st, 14) != 0;
		c->alarm_hi = sqlite3_column_double(st, 15);
	}
	sqlite3_finalize(st);
	return n;
}

bool db_save_channel(const channel_t *c){
	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO channels VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);",
	                      -1, &st, NULL) != SQLITE_OK){
		return false;
	}
	sqlite3_bind_int(st, 1, c->ch_id);
	sqlite3_bind_text(st, 2, c->fw_name, -1, SQLITE_TRANSIENT);
	sqlite3_bind_int(st, 3, c->driver);
	sqlite3_bind_int(st, 4, c->pin);
	sqlite3_bind_int(st, 5, c->quantity);
	sqlite3_bind_int(st, 6, c->scale_exp);
	sqlite3_bind_text16(st, 7, c->name, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text16(st, 8, c->unit, -1, SQLITE_TRANSIENT);
	sqlite3_bind_int(st, 9, (int)c->color);
	sqlite3_bind_int(st, 10, c->visible);
	sqlite3_bind_double(st, 11, c->gain);
	sqlite3_bind_double(st, 12, c->offset);
	sqlite3_bind_int(st, 13, c->use_lo);
	sqlite3_bind_double(st, 14, c->alarm_lo);
	sqlite3_bind_int(st, 15, c->use_hi);
	sqlite3_bind_double(st, 16, c->alarm_hi);

	bool ok = sqlite3_step(st) == SQLITE_DONE;
	sqlite3_finalize(st);
	return ok;
}

bool db_delete_channel(int ch_id){
	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, "DELETE FROM channels WHERE ch_id = ?;", -1, &st, NULL) != SQLITE_OK) return false;
	sqlite3_bind_int(st, 1, ch_id);
	bool ok = sqlite3_step(st) == SQLITE_DONE;
	sqlite3_finalize(st);
	return ok;
}

// rssi NULL = ESP32 cũ chưa gửi RSSI
int db_load_students(student_t *s, int max){
	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, "SELECT mssv, name, rssi, first_seen, last_seen, count FROM students"
	                          " ORDER BY last_seen DESC;", -1, &st, NULL) != SQLITE_OK){
		return 0;
	}
	int n = 0;
	while(n < max && sqlite3_step(st) == SQLITE_ROW){
		student_t *x = &s[n++];
		memset(x, 0, sizeof(*x));
		const char *mssv = (const char *)sqlite3_column_text(st, 0);
		lstrcpynA(x->mssv, mssv ? mssv : "", sizeof(x->mssv));
		const wchar_t *name = (const wchar_t *)sqlite3_column_text16(st, 1);
		lstrcpynW(x->name, name ? name : L"", 48);
		x->has_rssi = sqlite3_column_type(st, 2) != SQLITE_NULL;
		x->rssi = sqlite3_column_int(st, 2);
		x->first_seen = sqlite3_column_int64(st, 3);
		x->last_seen = sqlite3_column_int64(st, 4);
		x->count = sqlite3_column_int(st, 5);
	}
	sqlite3_finalize(st);
	return n;
}

bool db_save_student(const student_t *s){
	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO students VALUES(?,?,?,?,?,?);", -1, &st, NULL) != SQLITE_OK){
		return false;
	}
	sqlite3_bind_text(st, 1, s->mssv, -1, SQLITE_TRANSIENT);
	sqlite3_bind_text16(st, 2, s->name, -1, SQLITE_TRANSIENT);
	if(s->has_rssi) sqlite3_bind_int(st, 3, s->rssi); else sqlite3_bind_null(st, 3);
	sqlite3_bind_int64(st, 4, s->first_seen);
	sqlite3_bind_int64(st, 5, s->last_seen);
	sqlite3_bind_int(st, 6, s->count);
	bool ok = sqlite3_step(st) == SQLITE_DONE;
	sqlite3_finalize(st);
	return ok;
}

bool db_clear_students(void){
	return exec("DELETE FROM students;");
}

bool db_insert_sample(long long ts, int ch_id, double value, int status){
	sqlite3_bind_int64(st_insert, 1, ts);
	sqlite3_bind_int(st_insert, 2, ch_id);
	sqlite3_bind_double(st_insert, 3, value);
	sqlite3_bind_int(st_insert, 4, status);
	bool ok = sqlite3_step(st_insert) == SQLITE_DONE;
	sqlite3_reset(st_insert);
	return ok;
}

int db_query(long long from, long long to, long long bucket_ms, bool ok_only, db_sample_cb cb, void *ctx){
	const char *sql;
	if(bucket_ms > 0){
		sql = "SELECT (ts / ?3) * ?3 + ?3 / 2, ch_id, AVG(value), MAX(status) FROM samples"
		      " WHERE ts BETWEEN ?1 AND ?2 AND status = 0 GROUP BY 1, 2 ORDER BY 1;";
	}else if(ok_only){
		sql = "SELECT ts, ch_id, value, status FROM samples WHERE ts BETWEEN ?1 AND ?2 AND status = 0 ORDER BY ts;";
	}else{
		sql = "SELECT ts, ch_id, value, status FROM samples WHERE ts BETWEEN ?1 AND ?2 ORDER BY ts;";
	}

	sqlite3_stmt *st;
	if(sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) return 0;
	sqlite3_bind_int64(st, 1, from);
	sqlite3_bind_int64(st, 2, to);
	if(bucket_ms > 0) sqlite3_bind_int64(st, 3, bucket_ms);

	int n = 0;
	while(sqlite3_step(st) == SQLITE_ROW){
		cb(sqlite3_column_int64(st, 0), sqlite3_column_int(st, 1), sqlite3_column_double(st, 2),
		   sqlite3_column_int(st, 3), ctx);
		n++;
	}
	sqlite3_finalize(st);
	return n;
}
