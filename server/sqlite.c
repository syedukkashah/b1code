// The platform's SQLite, with handles as integers and text as pointer and length.
#ifdef _WIN32
#include <winsqlite/winsqlite3.h>
#else
#include <sqlite3.h>
#endif
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define DB(h) ((sqlite3 *)(uintptr_t)(h))
#define ST(h) ((sqlite3_stmt *)(uintptr_t)(h))

// `path` ends in NUL. Returns 0 when it cannot be opened.
uint64_t b1db_open(const unsigned char *path, size_t n) {
    sqlite3 *db = NULL;
    (void)n;
    if (sqlite3_open_v2((const char *)path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return 0;
    }
    sqlite3_busy_timeout(db, 5000);
    return (uint64_t)(uintptr_t)db;
}

int b1db_close(uint64_t db) { return sqlite3_close(DB(db)); }

// Runs every statement in `sql`, which ends in NUL.
int b1db_exec(uint64_t db, const unsigned char *sql, size_t n) {
    (void)n;
    return sqlite3_exec(DB(db), (const char *)sql, NULL, NULL, NULL);
}

uint64_t b1db_prepare(uint64_t db, const unsigned char *sql, size_t n) {
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(DB(db), (const char *)sql, (int)n, &statement, NULL) != SQLITE_OK) return 0;
    return (uint64_t)(uintptr_t)statement;
}

int b1db_finalize(uint64_t st) { return sqlite3_finalize(ST(st)); }

void b1db_reset(uint64_t st) {
    sqlite3_reset(ST(st));
    sqlite3_clear_bindings(ST(st));
}

// 1: a row, 0: done, -1: failed.
int b1db_step(uint64_t st) {
    int code = sqlite3_step(ST(st));
    return code == SQLITE_ROW ? 1 : code == SQLITE_DONE ? 0 : -1;
}

int b1db_bind_text(uint64_t st, int at, const unsigned char *text, size_t n) {
    return sqlite3_bind_text64(ST(st), at, n ? (const char *)text : "", n, SQLITE_TRANSIENT, SQLITE_UTF8);
}

int b1db_bind_int(uint64_t st, int at, int64_t value) { return sqlite3_bind_int64(ST(st), at, value); }

int b1db_bind_null(uint64_t st, int at) { return sqlite3_bind_null(ST(st), at); }

int b1db_is_null(uint64_t st, int at) { return sqlite3_column_type(ST(st), at) == SQLITE_NULL; }

int64_t b1db_column_int(uint64_t st, int at) { return sqlite3_column_int64(ST(st), at); }

uint64_t b1db_column_len(uint64_t st, int at) {
    sqlite3_column_text(ST(st), at);
    return (uint64_t)sqlite3_column_bytes(ST(st), at);
}

// `n` is what b1db_column_len said.
void b1db_column_copy(uint64_t st, int at, unsigned char *out, size_t n) {
    const unsigned char *text = sqlite3_column_text(ST(st), at);
    size_t have = (size_t)sqlite3_column_bytes(ST(st), at);
    if (text) memcpy(out, text, have < n ? have : n);
}

uint64_t b1db_error(uint64_t db, unsigned char *out, size_t n) {
    const char *text = sqlite3_errmsg(DB(db));
    size_t have = strlen(text);
    if (have > n) have = n;
    memcpy(out, text, have);
    return have;
}

int64_t b1db_rowid(uint64_t db) { return sqlite3_last_insert_rowid(DB(db)); }
