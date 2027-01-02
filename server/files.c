// Copies a file and keeps its modification time, which Blood's own copy does not.
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Paths are UTF-8 and end in NUL. Answers 1 when the copy is complete.
int32_t b1files_copy(const uint8_t *from, size_t from_len, const uint8_t *to, size_t to_len) {
    wchar_t a[4096], b[4096];
    (void)from_len; (void)to_len;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)from, -1, a, 4096)) return 0;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)to, -1, b, 4096)) return 0;
    return CopyFileW(a, b, FALSE) ? 1 : 0;
}
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int32_t b1files_copy(const uint8_t *from, size_t from_len, const uint8_t *to, size_t to_len) {
    (void)from_len; (void)to_len;
    int in = open((const char *)from, O_RDONLY);
    if (in < 0) return 0;
    struct stat s;
    int out = fstat(in, &s) == 0 ? open((const char *)to, O_WRONLY | O_CREAT | O_TRUNC, 0600) : -1;
    int ok = out >= 0;
    char buf[65536];
    ssize_t n = 0;
    while (ok && (n = read(in, buf, sizeof buf)) > 0) {
        for (ssize_t at = 0; ok && at < n;) {
            ssize_t w = write(out, buf + at, (size_t)(n - at));
            if (w <= 0) ok = 0; else at += w;
        }
    }
    if (n < 0) ok = 0;
#ifdef __APPLE__
    struct timespec times[2] = {s.st_atimespec, s.st_mtimespec};
#else
    struct timespec times[2] = {s.st_atim, s.st_mtim};
#endif
    if (ok && futimens(out, times) != 0) ok = 0;
    if (out >= 0 && close(out) != 0) ok = 0;
    close(in);
    return ok;
}
#endif
