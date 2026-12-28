#include "proc.h"
#include "paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

void nr_sibling_exe(char *out, size_t n, const char *name)
{
    char file[128];
#ifdef _WIN32
    snprintf(file, sizeof(file), "%s.exe", name);
#else
    snprintf(file, sizeof(file), "%s", name);
#endif
    nr_path_join(out, n, nr_exe_folder(), file);
}

void nr_session_token(char out[33])
{
    u8 r[16];
    int i;
    bool ok = false;
#ifdef _WIN32
    ok = BCryptGenRandom(NULL, r, sizeof(r), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    {
        FILE *f = fopen("/dev/urandom", "rb");
        if (f) { ok = fread(r, 1, sizeof(r), f) == sizeof(r); fclose(f); }
    }
#endif
    if (!ok) {
        /* no system RNG: mix every cheap source through splitmix64 (the token
         * is a usage convention, not a secret; see proc.h) */
        u64 s = (u64)time(NULL) ^ ((u64)clock() << 20) ^ (u64)(size_t)&r ^ ((u64)(size_t)out << 32);
#ifdef _WIN32
        s ^= ((u64)GetCurrentProcessId() << 40) ^ (u64)GetTickCount();
#else
        s ^= (u64)getpid() << 40;
#endif
        for (i = 0; i < 16; i++) {
            u64 z;
            s += 0x9E3779B97F4A7C15ull;
            z = s;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            r[i] = (u8)((z ^ (z >> 31)) >> 24);
        }
    }
    for (i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", r[i]);
}

bool nr_session_valid(const char *arg)
{
    const char *env = getenv(NR_SESSION_ENV);
    size_t i;
    if (!arg || !env || strlen(arg) != 32 || strcmp(arg, env) != 0) return false;
    for (i = 0; i < 32; i++) {
        char c = arg[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

#ifdef _WIN32
struct nr_proc { HANDLE h; };

/* CreateProcess accepts at most 32767 characters of command line */
#define CMD_MAX 32767

static wchar_t *utf8_to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n)) { free(w); w = NULL; }
    return w;
}

/* appends one argument quoted for CommandLineToArgvW; false if it does not fit */
static bool append_arg(wchar_t *cmd, size_t cap, const char *a)
{
    wchar_t *w = utf8_to_wide(a);
    size_t l = wcslen(cmd), i, bs = 0;
    if (!w) return false;
    if (l && l + 1 < cap) cmd[l++] = L' ';
    if (l + 1 >= cap) { free(w); return false; }
    cmd[l++] = L'"';
    for (i = 0; w[i]; i++) {
        if (w[i] == L'\\') { bs++; if (l + 1 >= cap) break; cmd[l++] = w[i]; continue; }
        if (w[i] == L'"') {
            /* double the pending backslashes, then escape the quote */
            if (l + bs + 2 >= cap) break;
            while (bs-- > 0) cmd[l++] = L'\\';
            cmd[l++] = L'\\';
        }
        bs = 0;
        if (l + 1 >= cap) break;
        cmd[l++] = w[i];
    }
    if (w[i] || l + bs + 2 >= cap) { free(w); cmd[0] = 0; return false; }
    free(w);
    while (bs-- > 0) cmd[l++] = L'\\';   /* backslashes before the closing quote */
    cmd[l++] = L'"';
    cmd[l] = 0;
    return true;
}

/* copy of this process' environment without 'name', plus name=value; the
 * parent's own environment is never modified */
static wchar_t *child_env(const char *name, const char *value)
{
    wchar_t *base = GetEnvironmentStringsW(), *wn = utf8_to_wide(name), *wv = utf8_to_wide(value ? value : "");
    wchar_t *out = NULL, *e;
    size_t total = 0, nl, vl, o = 0;
    if (!base || !wn || !wv) goto done;
    nl = wcslen(wn); vl = wcslen(wv);
    for (e = base; *e; e += wcslen(e) + 1) total += wcslen(e) + 1;
    out = (wchar_t *)malloc(sizeof(wchar_t) * (total + nl + vl + 3));
    if (!out) goto done;
    for (e = base; *e; e += wcslen(e) + 1) {
        size_t l = wcslen(e);
        /* entries such as "=C:=C:\\" start with '=': compare after it */
        if (l > nl && e[nl] == L'=' && _wcsnicmp(e, wn, nl) == 0) continue;
        memcpy(out + o, e, sizeof(wchar_t) * (l + 1));
        o += l + 1;
    }
    memcpy(out + o, wn, sizeof(wchar_t) * nl); o += nl;
    out[o++] = L'=';
    memcpy(out + o, wv, sizeof(wchar_t) * vl); o += vl;
    out[o++] = 0;
    out[o] = 0;
done:
    if (base) FreeEnvironmentStringsW(base);
    free(wn); free(wv);
    return out;
}

nr_proc *nr_proc_spawn(const char *const *argv, const char *env_name, const char *env_value, char *err, size_t n)
{
    wchar_t *cmd, *exe, *env = NULL;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    nr_proc *p;
    int i;
    BOOL ok;
    cmd = (wchar_t *)malloc(sizeof(wchar_t) * (CMD_MAX + 1));
    if (!cmd) { snprintf(err, n, "out of memory"); return NULL; }
    cmd[0] = 0;
    for (i = 0; argv[i]; i++) {
        if (!append_arg(cmd, CMD_MAX + 1, argv[i])) { free(cmd); snprintf(err, n, "command line too long or not valid UTF-8"); return NULL; }
    }
    exe = utf8_to_wide(argv[0]);
    if (!exe) { free(cmd); snprintf(err, n, "invalid path"); return NULL; }
    if (env_name) {
        env = child_env(env_name, env_value);
        if (!env) { free(cmd); free(exe); snprintf(err, n, "cannot build the environment"); return NULL; }
    }
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    /* a console program gets no window of its own; the others ignore the flag */
    ok = CreateProcessW(exe, cmd, NULL, NULL, FALSE, (env ? CREATE_UNICODE_ENVIRONMENT : 0) | CREATE_NO_WINDOW, env, NULL, &si, &pi);
    if (!ok) snprintf(err, n, "cannot start %s (error %lu)", argv[0], (unsigned long)GetLastError());
    free(cmd); free(exe); free(env);
    if (!ok) return NULL;
    CloseHandle(pi.hThread);
    p = (nr_proc *)calloc(1, sizeof(*p));
    if (!p) { CloseHandle(pi.hProcess); snprintf(err, n, "out of memory"); return NULL; }
    p->h = pi.hProcess;
    return p;
}

bool nr_proc_done(nr_proc *p, int *code)
{
    DWORD c = 0;
    if (WaitForSingleObject(p->h, 0) != WAIT_OBJECT_0) return false;
    GetExitCodeProcess(p->h, &c);
    if (code) *code = (int)c;
    return true;
}

void nr_proc_free(nr_proc *p)
{
    if (!p) return;
    CloseHandle(p->h);
    free(p);
}
#else
struct nr_proc { pid_t pid; bool done; int code; };

/* children freed while still running: reaped later so they do not stay zombies */
static pid_t g_orphans[64];
static int g_norphans;

static void reap_orphans(void)
{
    int i = 0;
    while (i < g_norphans) {
        pid_t r = waitpid(g_orphans[i], NULL, WNOHANG);
        if (r == 0) { i++; continue; }
        g_orphans[i] = g_orphans[--g_norphans];   /* ended (or not our child any more) */
    }
}

nr_proc *nr_proc_spawn(const char *const *argv, const char *env_name, const char *env_value, char *err, size_t n)
{
    pid_t pid;
    int rc;
    nr_proc *p;
    char **env = environ, **copy = NULL, *entry = NULL;
    reap_orphans();
    if (env_name) {
        /* private copy of the environment: the parent's is never modified */
        size_t cnt = 0, nl = strlen(env_name), i, o = 0, el;
        while (environ[cnt]) cnt++;
        copy = (char **)calloc(cnt + 2, sizeof(char *));
        el = nl + 1 + strlen(env_value ? env_value : "") + 1;
        entry = (char *)malloc(el);
        if (!copy || !entry) { free(copy); free(entry); snprintf(err, n, "out of memory"); return NULL; }
        snprintf(entry, el, "%s=%s", env_name, env_value ? env_value : "");
        for (i = 0; i < cnt; i++)
            if (!(strncmp(environ[i], env_name, nl) == 0 && environ[i][nl] == '=')) copy[o++] = environ[i];
        copy[o++] = entry;
        copy[o] = NULL;
        env = copy;
    }
    rc = posix_spawn(&pid, argv[0], NULL, NULL, (char *const *)argv, env);
    free(copy);
    free(entry);
    if (rc != 0) { snprintf(err, n, "cannot start %s: %s", argv[0], strerror(rc)); return NULL; }
    p = (nr_proc *)calloc(1, sizeof(*p));
    if (!p) {
        if (g_norphans < (int)NR_ARRAY_COUNT(g_orphans)) g_orphans[g_norphans++] = pid;
        snprintf(err, n, "out of memory");
        return NULL;
    }
    p->pid = pid;
    return p;
}

bool nr_proc_done(nr_proc *p, int *code)
{
    int st = 0;
    if (!p->done) {
        pid_t r = waitpid(p->pid, &st, WNOHANG);
        if (r == 0) return false;
        p->done = true;
        p->code = r < 0 ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    }
    if (code) *code = p->code;
    return true;
}

void nr_proc_free(nr_proc *p)
{
    if (!p) return;
    if (!nr_proc_done(p, NULL)) {
        if (g_norphans < (int)NR_ARRAY_COUNT(g_orphans)) g_orphans[g_norphans++] = p->pid;
    }
    free(p);
    reap_orphans();
}
#endif
