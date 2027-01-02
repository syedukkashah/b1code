// Whether the user's system writes the time of day with 24 hours. look.blood declares this function.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int b1_clock_24h(void) {
    DWORD value = 0;
    int size = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME | LOCALE_RETURN_NUMBER, (LPWSTR)&value,
                               sizeof value / sizeof(WCHAR));
    return size > 0 && value == 1;
}
#else
#include <langinfo.h>
#include <locale.h>
#include <string.h>

int b1_clock_24h(void) {
    // A locale of its own: the process keeps the one it has.
    locale_t user = newlocale(LC_TIME_MASK, "", (locale_t)0);
    if (!user) return 0;
    const char *format = nl_langinfo_l(T_FMT, user);
    int twelve = strstr(format, "%r") || strstr(format, "%I") || strstr(format, "%l") || strstr(format, "%p");
    freelocale(user);
    return !twelve;
}
#endif

// The process diagnostics (diagnostics.blood).
#ifdef _WIN32
unsigned int b1_own_pid(void) { return GetCurrentProcessId(); }

size_t b1_own_path(unsigned char *into, size_t room) {
    WCHAR wide[32768];
    DWORD n = GetModuleFileNameW(NULL, wide, 32768);
    if (n == 0 || n >= 32768) return 0;
    int got = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, (int)n, (char *)into, (int)room, NULL, NULL);
    return got > 0 ? (size_t)got : 0;
}

int b1_signal(unsigned int pid, int kill_it) {
    (void)kill_it;
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!process) return (int)GetLastError();
    int error = TerminateProcess(process, 1) ? 0 : (int)GetLastError();
    CloseHandle(process);
    return error;
}
#else
#include <errno.h>
#include <signal.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <stdint.h>
#include <string.h>
#endif

unsigned int b1_own_pid(void) { return (unsigned int)getpid(); }

// The path of this executable in UTF-8, without a final zero. 0 if it is not known or has no room.
size_t b1_own_path(unsigned char *into, size_t room) {
#ifdef __APPLE__
    uint32_t size = (uint32_t)room;
    return _NSGetExecutablePath((char *)into, &size) == 0 ? strlen((char *)into) : 0;
#else
    ssize_t n = readlink("/proc/self/exe", (char *)into, room);
    return n > 0 && (size_t)n < room ? (size_t)n : 0;
#endif
}

int b1_signal(unsigned int pid, int kill_it) { return kill((pid_t)pid, kill_it ? SIGKILL : SIGINT) == 0 ? 0 : errno; }
#endif
