// Shells on pseudo-terminals: ConPTY on Windows, a pty elsewhere. pty.blood declares these functions.
//
// A reader and a writer thread per terminal move bytes between the shell and two buffers, so the UI
// never waits for a shell. The output buffer is bounded: a program that prints faster than the UI
// reads waits, as it would in any terminal.
//
// No shell outlives b1code. On Windows each shell and all it starts are in a job that ends with its
// last handle, even when b1code crashes. Elsewhere the kernel hangs up the terminal's session when
// the master closes, and `b1pty_close` also signals the shell's process group.
#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#define _GNU_SOURCE
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TERMINALS 64
#define OUT_CAP (1u << 20)
#define READ_CHUNK 65536
#define IN_MAX (8u << 20)

enum { ERR_FULL = 1000000, ERR_MEMORY = 1000001 };

#ifdef _WIN32
typedef CRITICAL_SECTION Lock;
typedef CONDITION_VARIABLE Cond;
#define lock(l) EnterCriticalSection(l)
#define unlock(l) LeaveCriticalSection(l)
#define wake_all(c) WakeAllConditionVariable(c)
#define wait_on(c, l) SleepConditionVariableCS(c, l, INFINITE)
#else
typedef pthread_mutex_t Lock;
typedef pthread_cond_t Cond;
#define lock(l) pthread_mutex_lock(l)
#define unlock(l) pthread_mutex_unlock(l)
#define wake_all(c) pthread_cond_broadcast(c)
#define wait_on(c, l) pthread_cond_wait(c, l)
#endif

typedef struct Terminal {
    int id;
    int refs; // under `all`: the table and each thread
    Lock l;
    Cond c;
    uint8_t *out; // ring of OUT_CAP
    size_t out_at, out_len;
    uint8_t *in;
    size_t in_len, in_cap;
    int closing;     // no more input or output is wanted
    int out_done;    // the shell's output has ended
    int exited;
    int exit_code, exit_signal;
    long long pid;
#ifdef _WIN32
    HPCON con;
    HANDLE in_write, out_read, process, job;
#else
    int master;
#endif
} Terminal;

static Terminal *table[MAX_TERMINALS];
static int next_id = 1;
// Set when a terminal has output or has ended, until `b1pty_news` is asked.
static int news;
static int stopping;

#ifdef _WIN32
static SRWLOCK all_lock = SRWLOCK_INIT;
#define lock_all() AcquireSRWLockExclusive(&all_lock)
#define unlock_all() ReleaseSRWLockExclusive(&all_lock)
#else
static pthread_mutex_t all_lock = PTHREAD_MUTEX_INITIALIZER;
#define lock_all() pthread_mutex_lock(&all_lock)
#define unlock_all() pthread_mutex_unlock(&all_lock)
#endif

static void tell_ui(void) {
    lock_all();
    news = 1;
    unlock_all();
}

static void release(Terminal *t) {
    lock_all();
    int left = --t->refs;
    unlock_all();
    if (left > 0) return;
#ifdef _WIN32
    if (t->in_write) CloseHandle(t->in_write);
    if (t->out_read) CloseHandle(t->out_read);
    if (t->process) CloseHandle(t->process);
    if (t->job) CloseHandle(t->job);
    DeleteCriticalSection(&t->l);
#else
    if (t->master >= 0) close(t->master);
    pthread_mutex_destroy(&t->l);
    pthread_cond_destroy(&t->c);
#endif
    free(t->out);
    free(t->in);
    free(t);
}

// The terminal with this id, held until `release`.
static Terminal *hold(int id) {
    Terminal *found = NULL;
    lock_all();
    for (int i = 0; i < MAX_TERMINALS; i++)
        if (table[i] && table[i]->id == id) {
            found = table[i];
            found->refs++;
            break;
        }
    unlock_all();
    return found;
}

// Put output in the ring, waiting for room. False when nobody wants it any more.
static int deliver(Terminal *t, const uint8_t *bytes, size_t n) {
    while (n > 0) {
        lock(&t->l);
        while (t->out_len == OUT_CAP && !t->closing) wait_on(&t->c, &t->l);
        if (t->closing) {
            unlock(&t->l);
            return 0;
        }
        size_t end = (t->out_at + t->out_len) % OUT_CAP;
        size_t part = OUT_CAP - t->out_len;
        if (part > n) part = n;
        if (part > OUT_CAP - end) part = OUT_CAP - end;
        memcpy(t->out + end, bytes, part);
        t->out_len += part;
        unlock(&t->l);
        bytes += part;
        n -= part;
        tell_ui();
    }
    return 1;
}

static void output_ended(Terminal *t) {
    lock(&t->l);
    t->out_done = 1;
    wake_all(&t->c);
    unlock(&t->l);
    tell_ui();
}

static void shell_exited(Terminal *t, int code, int sig) {
    lock(&t->l);
    t->exited = 1;
    t->exit_code = code;
    t->exit_signal = sig;
    wake_all(&t->c);
    unlock(&t->l);
    tell_ui();
}

// Wait for input to write. The caller frees it; NULL when the terminal is closing.
static uint8_t *take_input(Terminal *t, size_t *n) {
    lock(&t->l);
    while (t->in_len == 0 && !t->closing && !t->exited) wait_on(&t->c, &t->l);
    uint8_t *bytes = NULL;
    if (t->in_len > 0 && !t->closing) {
        bytes = t->in;
        *n = t->in_len;
        t->in = NULL;
        t->in_len = t->in_cap = 0;
    }
    unlock(&t->l);
    return bytes;
}

static Terminal *new_terminal(void) {
    Terminal *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->out = malloc(OUT_CAP);
    if (!t->out) {
        free(t);
        return NULL;
    }
    t->refs = 1;
#ifdef _WIN32
    InitializeCriticalSection(&t->l);
    InitializeConditionVariable(&t->c);
#else
    t->master = -1;
    pthread_mutex_init(&t->l, NULL);
    pthread_cond_init(&t->c, NULL);
#endif
    return t;
}

// Give the terminal an id and a place in the table; false when the table is full.
static int enlist(Terminal *t) {
    int ok = 0;
    lock_all();
    for (int i = 0; i < MAX_TERMINALS && !stopping; i++)
        if (!table[i]) {
            t->id = next_id++;
            t->refs++;
            table[i] = t;
            ok = 1;
            break;
        }
    unlock_all();
    return ok;
}

static void delist(Terminal *t) {
    int found = 0;
    lock_all();
    for (int i = 0; i < MAX_TERMINALS; i++)
        if (table[i] == t) {
            table[i] = NULL;
            found = 1;
        }
    unlock_all();
    if (found) release(t);
}

#ifdef _WIN32

static wchar_t *wide(const char *text, size_t n) {
    int len = MultiByteToWideChar(CP_UTF8, 0, text, (int)n, NULL, 0);
    wchar_t *w = calloc((size_t)len + 2, sizeof *w);
    if (w && len > 0) MultiByteToWideChar(CP_UTF8, 0, text, (int)n, w, len);
    return w;
}

static DWORD WINAPI read_thread(void *arg) {
    Terminal *t = arg;
    uint8_t *buf = malloc(READ_CHUNK);
    DWORD n;
    // After `closing` the pipe is still read to its end: older versions of ClosePseudoConsole wait
    // until their last output is taken.
    while (buf && ReadFile(t->out_read, buf, READ_CHUNK, &n, NULL) && n > 0) deliver(t, buf, n);
    free(buf);
    output_ended(t);
    release(t);
    return 0;
}

static DWORD WINAPI write_thread(void *arg) {
    Terminal *t = arg;
    size_t n = 0;
    uint8_t *bytes;
    while ((bytes = take_input(t, &n))) {
        size_t at = 0;
        while (at < n) {
            DWORD done = 0;
            if (!WriteFile(t->in_write, bytes + at, (DWORD)(n - at), &done, NULL) || done == 0) break;
            at += done;
        }
        free(bytes);
    }
    release(t);
    return 0;
}

// ClosePseudoConsole can wait for the output pipe to drain, so it never runs on the UI thread.
static DWORD WINAPI wait_thread(void *arg) {
    Terminal *t = arg;
    WaitForSingleObject(t->process, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(t->process, &code);
    // What the shell left running goes with its terminal.
    TerminateJobObject(t->job, 1);
    lock(&t->l);
    HPCON con = t->con;
    t->con = NULL;
    unlock(&t->l);
    if (con) ClosePseudoConsole(con);
    shell_exited(t, (int)code, 0);
    release(t);
    return 0;
}

static int start_thread(Terminal *t, LPTHREAD_START_ROUTINE run) {
    lock_all();
    t->refs++;
    unlock_all();
    HANDLE h = CreateThread(NULL, 0, run, t, 0, NULL);
    if (!h) {
        release(t);
        return 0;
    }
    CloseHandle(h);
    return 1;
}

// Start `command` (a Windows command line). `env` is NAME=value entries, each ending in NUL.
// Returns the terminal's id, or a negative error code.
int32_t b1pty_open(const uint8_t *command, size_t command_len, const uint8_t *cwd, size_t cwd_len,
                   const uint8_t *env, size_t env_len, uint32_t cols, uint32_t rows) {
    Terminal *t = new_terminal();
    if (!t) return -ERR_MEMORY;
    DWORD err = 0;
    HANDLE in_read = NULL, out_write = NULL;
    LPPROC_THREAD_ATTRIBUTE_LIST list = NULL;
    int listed = 0;
    PROCESS_INFORMATION pi = {0};
    wchar_t *wcommand = wide((const char *)command, command_len);
    wchar_t *wcwd = wide((const char *)cwd, cwd_len);
    // `wide` leaves two zeros at the end, which close the block.
    wchar_t *wenv = wide((const char *)env, env_len);
    if (!wcommand || !wcwd || !wenv) {
        err = ERR_MEMORY;
        goto fail;
    }
    if (!CreatePipe(&in_read, &t->in_write, NULL, 0) || !CreatePipe(&t->out_read, &out_write, NULL, 0)) {
        err = GetLastError();
        goto fail;
    }
    COORD size = {(SHORT)cols, (SHORT)rows};
    HRESULT hr = CreatePseudoConsole(size, in_read, out_write, 0, &t->con);
    if (FAILED(hr)) {
        t->con = NULL;
        err = HRESULT_CODE(hr) ? (DWORD)HRESULT_CODE(hr) : ERROR_GEN_FAILURE;
        goto fail;
    }
    t->job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!t->job || !SetInformationJobObject(t->job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
        err = GetLastError();
        goto fail;
    }
    SIZE_T list_size = 0;
    InitializeProcThreadAttributeList(NULL, 2, 0, &list_size);
    list = malloc(list_size);
    if (!list) {
        err = ERR_MEMORY;
        goto fail;
    }
    listed = InitializeProcThreadAttributeList(list, 2, 0, &list_size);
    if (!listed ||
        !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, t->con, sizeof t->con, NULL, NULL) ||
        // In the job from its first instruction, so nothing it starts can be outside.
        !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &t->job, sizeof t->job, NULL, NULL)) {
        err = GetLastError();
        goto fail;
    }
    STARTUPINFOEXW si = {0};
    si.StartupInfo.cb = sizeof si;
    // Without this a shell whose parent has redirected handles would use those.
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.lpAttributeList = list;
    // A parent that ignores Ctrl+C, such as a Git Bash job, hands that down: programs in the shell
    // could not be interrupted. b1code reads the key itself, so nothing here relies on it.
    SetConsoleCtrlHandler(NULL, FALSE);
    if (!CreateProcessW(NULL, wcommand, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                        wenv, wcwd[0] ? wcwd : NULL, &si.StartupInfo, &pi)) {
        err = GetLastError();
        goto fail;
    }
    CloseHandle(pi.hThread);
    t->process = pi.hProcess;
    t->pid = pi.dwProcessId;
    // The pseudo-console has its own copies.
    CloseHandle(in_read);
    CloseHandle(out_write);
    in_read = out_write = NULL;
    if (!enlist(t)) {
        err = ERR_FULL;
        goto fail;
    }
    int id = t->id;
    if (!start_thread(t, read_thread) || !start_thread(t, wait_thread) || !start_thread(t, write_thread)) {
        // The threads that did start end with the shell.
        TerminateJobObject(t->job, 1);
        lock(&t->l);
        t->closing = 1;
        wake_all(&t->c);
        unlock(&t->l);
        delist(t);
        err = ERR_MEMORY;
        id = 0;
    }
    DeleteProcThreadAttributeList(list);
    free(list);
    free(wcommand);
    free(wcwd);
    free(wenv);
    release(t);
    return id ? id : -(int32_t)err;

fail:
    if (t->job) TerminateJobObject(t->job, 1);
    if (out_write) CloseHandle(out_write);
    if (in_read) CloseHandle(in_read);
    // Nobody reads the output: without the pipe there is nothing to wait for.
    if (t->out_read) CloseHandle(t->out_read);
    t->out_read = NULL;
    if (t->con) ClosePseudoConsole(t->con);
    if (listed) DeleteProcThreadAttributeList(list);
    free(list);
    free(wcommand);
    free(wcwd);
    free(wenv);
    release(t);
    return err ? -(int32_t)err : -ERROR_GEN_FAILURE;
}

static void resize(Terminal *t, uint32_t cols, uint32_t rows) {
    COORD size = {(SHORT)cols, (SHORT)rows};
    lock(&t->l);
    if (t->con) ResizePseudoConsole(t->con, size);
    unlock(&t->l);
}

static void end_shell(Terminal *t) { TerminateJobObject(t->job, 1); }

static void nap(long ms) { Sleep((DWORD)ms); }

// Whether the shell has started something that still runs.
static int is_busy(Terminal *t) {
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info;
    if (!QueryInformationJobObject(t->job, JobObjectBasicAccountingInformation, &info, sizeof info, NULL)) return 0;
    return info.ActiveProcesses > 1;
}

#else // POSIX

extern char **environ;

static void *read_thread(void *arg) {
    Terminal *t = arg;
    uint8_t *buf = malloc(READ_CHUNK);
    while (buf) {
        struct pollfd p = {t->master, POLLIN, 0};
        // A timeout, because a process that left the session can keep the terminal open.
        int ready = poll(&p, 1, 200);
        if (ready < 0 && errno != EINTR) break;
        lock(&t->l);
        int stop = t->closing || (ready == 0 && t->exited);
        unlock(&t->l);
        if (stop) break;
        if (ready <= 0) continue;
        ssize_t n = read(t->master, buf, READ_CHUNK);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        // Linux reports the end as EIO.
        if (n <= 0 || !deliver(t, buf, (size_t)n)) break;
    }
    free(buf);
    output_ended(t);
    release(t);
    return NULL;
}

static void *write_thread(void *arg) {
    Terminal *t = arg;
    size_t n = 0;
    uint8_t *bytes;
    while ((bytes = take_input(t, &n))) {
        size_t at = 0;
        while (at < n) {
            ssize_t done = write(t->master, bytes + at, n - at);
            if (done > 0) {
                at += (size_t)done;
                continue;
            }
            if (done < 0 && errno != EAGAIN && errno != EINTR) break;
            struct pollfd p = {t->master, POLLOUT, 0};
            poll(&p, 1, 200);
            lock(&t->l);
            int stop = t->closing || t->exited;
            unlock(&t->l);
            if (stop) break;
        }
        free(bytes);
    }
    release(t);
    return NULL;
}

static void nap(long ms) {
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000000};
    nanosleep(&ts, NULL);
}

static void *wait_thread(void *arg) {
    Terminal *t = arg;
    int status = 0, ended = 0, since_close = 0;
    while (!ended) {
        pid_t got = waitpid((pid_t)t->pid, &status, WNOHANG);
        if (got == (pid_t)t->pid || (got < 0 && errno != EINTR)) {
            ended = 1;
            break;
        }
        lock(&t->l);
        int closing = t->closing;
        unlock(&t->l);
        // A shell that ignores the hangup is killed after a second, as in t1code.
        if (closing && ++since_close == 50) kill(-(pid_t)t->pid, SIGKILL);
        nap(20);
    }
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    int sig = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    shell_exited(t, code, sig);
    release(t);
    return NULL;
}

static int start_thread(Terminal *t, void *(*run)(void *)) {
    lock_all();
    t->refs++;
    unlock_all();
    pthread_t thread;
    // The UI's signals are not for these threads.
    sigset_t block, before;
    sigfillset(&block);
    pthread_sigmask(SIG_SETMASK, &block, &before);
    int err = pthread_create(&thread, NULL, run, t);
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    if (err) {
        release(t);
        return 0;
    }
    pthread_detach(thread);
    return 1;
}

// Split NUL-terminated entries into a NULL-terminated array that points into `block`.
static char **entries(char *block, size_t n) {
    size_t count = 0;
    for (size_t i = 0; i < n; i++) count += block[i] == 0;
    char **list = calloc(count + 1, sizeof *list);
    if (!list) return NULL;
    char *at = block;
    for (size_t i = 0; i < count; i++) {
        list[i] = at;
        at += strlen(at) + 1;
    }
    return list;
}

static char *copy(const uint8_t *bytes, size_t n) {
    char *text = malloc(n + 1);
    if (text) {
        memcpy(text, bytes, n);
        text[n] = 0;
    }
    return text;
}

// Start `command`: a program and its arguments, each ending in NUL. See the Windows version.
int32_t b1pty_open(const uint8_t *command, size_t command_len, const uint8_t *cwd, size_t cwd_len,
                   const uint8_t *env, size_t env_len, uint32_t cols, uint32_t rows) {
    Terminal *t = new_terminal();
    if (!t) return -ERR_MEMORY;
    int err = 0, tell[2] = {-1, -1}, slave = -1;
    char *argv_block = copy(command, command_len), *dir = copy(cwd, cwd_len), *env_block = copy(env, env_len);
    char **argv = argv_block ? entries(argv_block, command_len) : NULL;
    char **envp = env_block ? entries(env_block, env_len) : NULL;
    if (!argv || !argv[0] || !envp || !dir) {
        err = ERR_MEMORY;
        goto fail;
    }
    t->master = posix_openpt(O_RDWR | O_NOCTTY);
    if (t->master < 0 || grantpt(t->master) || unlockpt(t->master)) {
        err = errno;
        goto fail;
    }
    const char *name = ptsname(t->master);
    slave = name ? open(name, O_RDWR | O_NOCTTY) : -1;
    if (slave < 0 || pipe(tell)) {
        err = errno;
        goto fail;
    }
    fcntl(t->master, F_SETFD, FD_CLOEXEC);
    fcntl(t->master, F_SETFL, fcntl(t->master, F_GETFL) | O_NONBLOCK);
    fcntl(tell[1], F_SETFD, FD_CLOEXEC);
    struct winsize size = {(unsigned short)rows, (unsigned short)cols, 0, 0};
    ioctl(slave, TIOCSWINSZ, &size);
#ifdef IUTF8
    struct termios modes;
    if (!tcgetattr(slave, &modes)) {
        modes.c_iflag |= IUTF8;
        tcsetattr(slave, TCSANOW, &modes);
    }
#endif
    long max_fd = sysconf(_SC_OPEN_MAX);
    if (max_fd < 0 || max_fd > 65536) max_fd = 65536;
    pid_t pid = fork();
    if (pid < 0) {
        err = errno;
        goto fail;
    }
    if (pid == 0) {
        // Only async-signal-safe calls: other threads may have held locks at the fork.
        setsid();
        ioctl(slave, TIOCSCTTY, 0);
        dup2(slave, 0);
        dup2(slave, 1);
        dup2(slave, 2);
        for (int s = 1; s < NSIG; s++) signal(s, SIG_DFL);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        for (int fd = 3; fd < max_fd; fd++)
            if (fd != tell[1]) close(fd);
        int bad = 0;
        if (dir[0] && chdir(dir)) bad = errno;
        if (!bad) {
            environ = envp;
            execvp(argv[0], argv);
            bad = errno;
        }
        if (write(tell[1], &bad, sizeof bad) < 0) _exit(126);
        _exit(127);
    }
    close(tell[1]);
    tell[1] = -1;
    int bad = 0;
    ssize_t got;
    do got = read(tell[0], &bad, sizeof bad);
    while (got < 0 && errno == EINTR);
    if (got == (ssize_t)sizeof bad) {
        waitpid(pid, NULL, 0);
        err = bad;
        goto fail;
    }
    t->pid = pid;
    if (!enlist(t)) {
        kill(-pid, SIGKILL);
        waitpid(pid, NULL, 0);
        err = ERR_FULL;
        goto fail;
    }
    int id = t->id;
    if (!start_thread(t, wait_thread)) {
        kill(-pid, SIGKILL);
        waitpid(pid, NULL, 0);
        delist(t);
        err = ERR_MEMORY;
        goto fail;
    }
    if (!start_thread(t, read_thread) || !start_thread(t, write_thread)) {
        kill(-pid, SIGKILL);
        lock(&t->l);
        t->closing = 1;
        wake_all(&t->c);
        unlock(&t->l);
        delist(t);
        err = ERR_MEMORY;
        id = 0;
    }
    close(tell[0]);
    close(slave);
    free(argv);
    free(argv_block);
    free(envp);
    free(env_block);
    free(dir);
    release(t);
    return id ? id : -err;

fail:
    if (tell[0] >= 0) close(tell[0]);
    if (tell[1] >= 0) close(tell[1]);
    if (slave >= 0) close(slave);
    free(argv);
    free(argv_block);
    free(envp);
    free(env_block);
    free(dir);
    release(t);
    return err ? -err : -EIO;
}

static void resize(Terminal *t, uint32_t cols, uint32_t rows) {
    struct winsize size = {(unsigned short)rows, (unsigned short)cols, 0, 0};
    ioctl(t->master, TIOCSWINSZ, &size);
}

static void end_shell(Terminal *t) {
    lock(&t->l);
    int exited = t->exited;
    unlock(&t->l);
    if (exited) return;
    // A program in the foreground is its own process group.
    pid_t front = tcgetpgrp(t->master);
    if (front > 0 && front != (pid_t)t->pid) kill(-front, SIGHUP);
    kill(-(pid_t)t->pid, SIGHUP);
    kill(-(pid_t)t->pid, SIGCONT);
}

static int is_busy(Terminal *t) {
    pid_t front = tcgetpgrp(t->master);
    return front > 0 && front != (pid_t)t->pid;
}

#endif

// Move up to `cap` bytes of output to `buf`. Returns how many; -1 when the output has ended and all
// of it was read, or there is no such terminal.
int64_t b1pty_read(int32_t id, uint8_t *buf, size_t cap) {
    Terminal *t = hold(id);
    if (!t) return -1;
    size_t n = 0;
    lock(&t->l);
    while (n < cap && t->out_len > 0) {
        size_t part = OUT_CAP - t->out_at;
        if (part > t->out_len) part = t->out_len;
        if (part > cap - n) part = cap - n;
        memcpy(buf + n, t->out + t->out_at, part);
        t->out_at = (t->out_at + part) % OUT_CAP;
        t->out_len -= part;
        n += part;
    }
    int done = n == 0 && t->out_done;
    if (n > 0) wake_all(&t->c);
    unlock(&t->l);
    release(t);
    return done ? -1 : (int64_t)n;
}

// Queue input for the shell. False when it cannot take any more.
int32_t b1pty_write(int32_t id, const uint8_t *bytes, size_t n) {
    Terminal *t = hold(id);
    if (!t) return 0;
    int ok = 0;
    lock(&t->l);
    if (!t->closing && !t->exited && n <= IN_MAX - t->in_len) {
        size_t need = t->in_len + n;
        if (need > t->in_cap) {
            size_t cap = need < 256 ? 256 : need * 2;
            uint8_t *grown = realloc(t->in, cap);
            if (grown) {
                t->in = grown;
                t->in_cap = cap;
            }
        }
        if (need <= t->in_cap) {
            if (n > 0) memcpy(t->in + t->in_len, bytes, n);
            t->in_len = need;
            ok = 1;
            wake_all(&t->c);
        }
    }
    unlock(&t->l);
    release(t);
    return ok;
}

void b1pty_resize(int32_t id, uint32_t cols, uint32_t rows) {
    Terminal *t = hold(id);
    if (!t) return;
    resize(t, cols, rows);
    release(t);
}

// 1 when the shell has something running, 0 when it waits for a command.
int32_t b1pty_busy(int32_t id) {
    Terminal *t = hold(id);
    if (!t) return 0;
    int busy = is_busy(t);
    release(t);
    return busy;
}

int64_t b1pty_pid(int32_t id) {
    Terminal *t = hold(id);
    if (!t) return 0;
    long long pid = t->pid;
    release(t);
    return pid;
}

// How the shell ended: the signal in the high half and the exit code in the low one. -1 while it
// runs. An exit code is only told once the output is complete, so nothing is lost behind it.
int64_t b1pty_exit(int32_t id) {
    Terminal *t = hold(id);
    if (!t) return -1;
    lock(&t->l);
    int64_t how = t->exited && t->out_done ? ((int64_t)t->exit_signal << 32) | (uint32_t)t->exit_code : -1;
    unlock(&t->l);
    release(t);
    return how;
}

// End the shell and everything it started, and forget the terminal.
void b1pty_close(int32_t id) {
    Terminal *t = hold(id);
    if (!t) return;
    end_shell(t);
    lock(&t->l);
    t->closing = 1;
    wake_all(&t->c);
    unlock(&t->l);
    delist(t);
    release(t);
}

// 1 when a terminal has had output or has ended since the last call.
int32_t b1pty_news(void) {
    lock_all();
    int got = news;
    news = 0;
    unlock_all();
    return got;
}

// How many terminals are open.
int32_t b1pty_count(void) {
    int count = 0;
    lock_all();
    for (int i = 0; i < MAX_TERMINALS; i++) count += table[i] != NULL;
    unlock_all();
    return count;
}

static int has_exited(Terminal *t) {
    lock(&t->l);
    int exited = t->exited;
    unlock(&t->l);
    return exited;
}

// End every shell and wait until they are gone. Nothing can be opened afterwards.
void b1pty_close_all(void) {
    Terminal *open[MAX_TERMINALS];
    int count = 0;
    lock_all();
    stopping = 1;
    for (int i = 0; i < MAX_TERMINALS; i++)
        if (table[i]) {
            open[count++] = table[i];
            table[i]->refs++;
        }
    unlock_all();
    for (int i = 0; i < count; i++) b1pty_close(open[i]->id);
    // `wait_thread` kills a shell that ignores the hangup after a second.
    int left = 75;
    for (int i = 0; i < count; i++) {
        while (left > 0 && !has_exited(open[i])) {
            nap(20);
            left--;
        }
        release(open[i]);
    }
}
