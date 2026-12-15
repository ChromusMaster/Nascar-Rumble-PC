/* Crash and error reports (see crash.h). The handler only uses memory that
 * was prepared at start (the report header) and the log ring buffer, and
 * writes with the lowest-level file calls available. */
#include "crash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/utsname.h>
#endif

#ifndef NR_ISSUES_URL
#define NR_ISSUES_URL ""
#endif
#ifndef NR_GIT_COMMIT
#define NR_GIT_COMMIT "unknown"
#endif

static char g_header[2048];
static char g_dir[1024];
static char g_program[32] = "nrengine";

const char *nr_issues_url(void)
{
    return NR_ISSUES_URL[0] ? NR_ISSUES_URL : "the Issues page of the repository this copy was built from";
}

const char *nr_build_commit(void) { return NR_GIT_COMMIT; }

static void build_header(void)
{
    char os[256];   /* uname fields are up to 65 bytes each */
#ifdef _WIN32
    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    snprintf(os, sizeof(os), "Windows (%s)", si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ? "x64" :
             si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ? "ARM64" : "x86");
#else
    struct utsname u;
    if (uname(&u) == 0) snprintf(os, sizeof(os), "%s %s %s", u.sysname, u.release, u.machine);
    else snprintf(os, sizeof(os), "POSIX");
#endif
    snprintf(g_header, sizeof(g_header),
             "NR Engine problem report\n"
             "========================\n"
             "Program: %s\n"
             "Version: %s\n"
             "Commit:  %s\n"
             "System:  %s\n",
             g_program, NR_VERSION_STRING, NR_GIT_COMMIT, os);
}

static const char *instructions(void)
{
    static char text[1024];
    if (!text[0])
        snprintf(text, sizeof(text),
                 "\nHow to report this problem\n"
                 "--------------------------\n"
                 "1. Open %s\n"
                 "   (a copy built from a fork reports to that fork).\n"
                 "2. Create a new issue. Describe what you were doing and attach this file\n"
                 "   and nrengine.log from the same folder.\n"
                 "3. Do not attach game files, disc images, memory cards, BIOS files or\n"
                 "   screenshots of copyrighted content beyond what shows the problem.\n",
                 nr_issues_url());
    return text;
}

/* ------------------------------------------------------------ writing */

#ifdef _WIN32
typedef HANDLE out_t;
static out_t out_open(const char *path)
{
    wchar_t w[1100];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1100)) return INVALID_HANDLE_VALUE;
    return CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}
static bool out_ok(out_t h) { return h != INVALID_HANDLE_VALUE; }
static void out_str(out_t h, const char *s) { DWORD n; WriteFile(h, s, (DWORD)strlen(s), &n, NULL); }
static bool out_close(out_t h) { return CloseHandle(h) != 0; }
#else
typedef int out_t;
static out_t out_open(const char *path) { return open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); }
static bool out_ok(out_t h) { return h >= 0; }
static void out_str(out_t h, const char *s) { size_t n = strlen(s); while (n) { ssize_t k = write(h, s, n); if (k <= 0) break; s += k; n -= (size_t)k; } }
static bool out_close(out_t h) { return close(h) == 0; }
#endif

static void out_log_tail(out_t h)
{
    char line[NR_LOG_RING_LINE];
    int i, n = nr_log_ring_count();
    out_str(h, "\nLast log lines\n--------------\n");
    for (i = 0; i < n; i++) {
        nr_log_ring_line(i, line, sizeof(line));
        out_str(h, line);
        out_str(h, "\n");
    }
}

bool nr_crash_write_report(const char *path, const char *cause)
{
    out_t h = out_open(path);
    if (!out_ok(h)) return false;
    if (!g_header[0]) build_header();
    out_str(h, g_header);
    out_str(h, "Cause:   ");
    out_str(h, cause);
    out_str(h, "\n");
    out_log_tail(h);
    out_str(h, instructions());
    return out_close(h);
}

/* report file name with a time stamp; only calls usable in a crash */
static void report_path(char *out, size_t n)
{
#ifdef _WIN32
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(out, n, "%s\\%s-crash-%04u%02u%02u-%02u%02u%02u.txt", g_dir, g_program, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
#else
    snprintf(out, n, "%s/%s-crash-%lld.txt", g_dir, g_program, (long long)time(NULL));
#endif
}

/* ------------------------------------------------------------ handlers */

#ifdef _WIN32
static LONG WINAPI on_exception(EXCEPTION_POINTERS *ep)
{
    char path[1200], cause[512], mod[MAX_PATH] = "?";
    const EXCEPTION_RECORD *r = ep->ExceptionRecord;
    HMODULE m = NULL;
    uintptr_t addr = (uintptr_t)r->ExceptionAddress, off = 0;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)r->ExceptionAddress, &m) && m) {
        GetModuleFileNameA(m, mod, sizeof(mod));
        off = addr - (uintptr_t)m;
    }
    snprintf(cause, sizeof(cause), "exception 0x%08lX at %p (%s+0x%llx)", (unsigned long)r->ExceptionCode,
             r->ExceptionAddress, mod, (unsigned long long)off);
    report_path(path, sizeof(path));
    nr_crash_write_report(path, cause);
    {
        char msg[1600];
        snprintf(msg, sizeof(msg), "NR Engine stopped because of an error.\n\nA report was saved to:\n%s\n\nPlease report it at:\n%s", path, nr_issues_url());
        MessageBoxA(NULL, msg, "NR Engine", MB_OK | MB_ICONERROR | MB_TASKMODAL);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
#else
static void on_signal(int sig)
{
    char path[1200];
    const char *name = sig == SIGSEGV ? "signal SIGSEGV (invalid memory access)" : sig == SIGBUS ? "signal SIGBUS" :
                       sig == SIGFPE ? "signal SIGFPE (arithmetic error)" : sig == SIGILL ? "signal SIGILL (illegal instruction)" :
                       sig == SIGABRT ? "signal SIGABRT (abort)" : "signal";
    report_path(path, sizeof(path));
    nr_crash_write_report(path, name);
    out_str(2, "\nNR Engine crashed. Report: ");
    out_str(2, path);
    out_str(2, "\nPlease report it at: ");
    out_str(2, nr_issues_url());
    out_str(2, "\n");
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

void nr_crash_init(const char *program, const char *report_dir)
{
    nr_strlcpy(g_program, program ? program : "nrengine", sizeof(g_program));
    nr_strlcpy(g_dir, report_dir && *report_dir ? report_dir : ".", sizeof(g_dir));
    build_header();
    instructions();   /* prepared now: nothing is formatted in the handler but the cause */
#ifdef _WIN32
    SetUnhandledExceptionFilter(on_exception);
#else
    {
        static const int sigs[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
        size_t i;
        for (i = 0; i < NR_ARRAY_COUNT(sigs); i++) {
            struct sigaction sa;
            memset(&sa, 0, sizeof(sa));
            sa.sa_handler = on_signal;
            sa.sa_flags = SA_RESETHAND;
            sigemptyset(&sa.sa_mask);
            sigaction(sigs[i], &sa, NULL);
        }
    }
#endif
}

void nr_crash_note_errors(void)
{
    int n = nr_log_error_count();
    if (!n) return;
    nr_log(NR_LOG_WARN, "report", "%d error(s) were logged in this run. If the problem is not explained above, report it:", n);
    nr_log(NR_LOG_WARN, "report", "  %s", nr_issues_url());
    nr_log(NR_LOG_WARN, "report", "  version %s, commit %s; attach this log (no game files, BIOS or disc images)", NR_VERSION_STRING, NR_GIT_COMMIT);
}
