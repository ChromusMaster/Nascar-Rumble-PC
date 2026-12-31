#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#ifndef _WIN32
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#else
#include <fcntl.h>
#include <io.h>
#endif
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

static nr_log_level g_level = NR_LOG_INFO;
static FILE *g_logfile = NULL;
static int g_errors;
/* last log lines, for crash reports */
#define LOG_RING 64
static char g_ring[LOG_RING][NR_LOG_RING_LINE];
static unsigned g_ring_next, g_ring_n;

int nr_log_error_count(void) { return g_errors; }
int nr_log_ring_count(void) { return (int)g_ring_n; }
void nr_log_ring_line(int i, char *out, size_t n)
{
    unsigned k;
    if (!n) return;
    if (i < 0 || (unsigned)i >= g_ring_n) { out[0] = 0; return; }
    k = (g_ring_next + LOG_RING - g_ring_n + (unsigned)i) % LOG_RING;
    nr_strlcpy(out, g_ring[k], n);
}

void nr_log_set_level(nr_log_level lvl) { g_level = lvl; }
nr_log_level nr_log_get_level(void) { return g_level; }

void nr_log_set_file(const char *path)
{
    if (g_logfile) { fclose(g_logfile); g_logfile = NULL; }
    if (path) g_logfile = nr_fopen(path, "w");
}

void nr_log(nr_log_level lvl, const char *sys, const char *fmt, ...)
{
    static const char *names[] = { "ERROR", "WARN", "INFO", "DEBUG", "TRACE" };
    char buf[2048];
    va_list ap;
    if (lvl > g_level) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (lvl == NR_LOG_ERROR) g_errors++;
    /* long lines are cut in the ring (the full line goes to the log) */
    snprintf(g_ring[g_ring_next], sizeof(g_ring[0]), "[%-5s] %-6s %.200s", names[lvl], sys, buf);
    g_ring_next = (g_ring_next + 1) % LOG_RING;
    if (g_ring_n < LOG_RING) g_ring_n++;
    fprintf(stderr, "[%-5s] %-6s %s\n", names[lvl], sys, buf);
    if (g_logfile) { fprintf(g_logfile, "[%-5s] %-6s %s\n", names[lvl], sys, buf); fflush(g_logfile); }
}

/* Each distinct unimplemented feature is reported once (with a counter at
 * shutdown) so logs stay readable but nothing is hidden. */
#define NR_MAX_UNIMPL 256
static struct { char key[96]; unsigned count; } g_unimpl[NR_MAX_UNIMPL];
static int g_unimpl_n;

void nr_unimplemented(const char *sys, const char *what)
{
    char key[96];
    int i;
    snprintf(key, sizeof(key), "%s:%s", sys, what);
    for (i = 0; i < g_unimpl_n; i++) {
        if (strcmp(g_unimpl[i].key, key) == 0) { g_unimpl[i].count++; return; }
    }
    if (g_unimpl_n < NR_MAX_UNIMPL) {
        nr_strlcpy(g_unimpl[g_unimpl_n].key, key, sizeof(g_unimpl[0].key));
        g_unimpl[g_unimpl_n].count = 1;
        g_unimpl_n++;
    }
    nr_log(NR_LOG_WARN, sys, "NOT IMPLEMENTED: %s", what);
}

void nr_unimplemented_report(void)
{
    int i;
    if (!g_unimpl_n) return;
    nr_log(NR_LOG_WARN, "unimpl", "Features NOT implemented that were used during this run:");
    for (i = 0; i < g_unimpl_n; i++) nr_log(NR_LOG_WARN, "unimpl", "  %s (x%u)", g_unimpl[i].key, g_unimpl[i].count);
}

int nr_unimplemented_count(void) { return g_unimpl_n; }

/* CRC32 (IEEE 802.3, reflected). The table is constant (it used to be built
 * on first use, a data race when two threads hashed at the same time). */
static const u32 k_crc_table[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu, 0x076DC419u, 0x706AF48Fu,
    0xE963A535u, 0x9E6495A3u, 0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u,
    0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u, 0x1DB71064u, 0x6AB020F2u,
    0xF3B97148u, 0x84BE41DEu, 0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu, 0x14015C4Fu, 0x63066CD9u,
    0xFA0F3D63u, 0x8D080DF5u, 0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u,
    0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu, 0x35B5A8FAu, 0x42B2986Cu,
    0xDBBBC9D6u, 0xACBCF940u, 0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u, 0x21B4F4B5u, 0x56B3C423u,
    0xCFBA9599u, 0xB8BDA50Fu, 0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u,
    0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du, 0x76DC4190u, 0x01DB7106u,
    0x98D220BCu, 0xEFD5102Au, 0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u, 0x7F6A0DBBu, 0x086D3D2Du,
    0x91646C97u, 0xE6635C01u, 0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu,
    0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u, 0x65B0D9C6u, 0x12B7E950u,
    0x8BBEB8EAu, 0xFCB9887Cu, 0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u, 0x4ADFA541u, 0x3DD895D7u,
    0xA4D1C46Du, 0xD3D6F4FBu, 0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u,
    0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u, 0x5005713Cu, 0x270241AAu,
    0xBE0B1010u, 0xC90C2086u, 0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u, 0x59B33D17u, 0x2EB40D81u,
    0xB7BD5C3Bu, 0xC0BA6CADu, 0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au,
    0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u, 0xE3630B12u, 0x94643B84u,
    0x0D6D6A3Eu, 0x7A6A5AA8u, 0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu, 0xF762575Du, 0x806567CBu,
    0x196C3671u, 0x6E6B06E7u, 0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu,
    0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u, 0xD6D6A3E8u, 0xA1D1937Eu,
    0x38D8C2C4u, 0x4FDFF252u, 0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u, 0xDF60EFC3u, 0xA867DF55u,
    0x316E8EEFu, 0x4669BE79u, 0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u,
    0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu, 0xC5BA3BBEu, 0xB2BD0B28u,
    0x2BB45A92u, 0x5CB36A04u, 0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au, 0x9C0906A9u, 0xEB0E363Fu,
    0x72076785u, 0x05005713u, 0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u,
    0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u, 0x86D3D2D4u, 0xF1D4E242u,
    0x68DDB3F8u, 0x1FDA836Eu, 0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu, 0x8F659EFFu, 0xF862AE69u,
    0x616BFFD3u, 0x166CCF45u, 0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u,
    0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu, 0xAED16A4Au, 0xD9D65ADCu,
    0x40DF0B66u, 0x37D83BF0u, 0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u, 0xBAD03605u, 0xCDD70693u,
    0x54DE5729u, 0x23D967BFu, 0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u,
    0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du,
};

u32 nr_crc32(u32 crc, const void *data, size_t len)
{
    const u8 *p = (const u8 *)data;
    crc = ~crc;
    while (len--) crc = k_crc_table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* SHA-1 (FIPS 180-1), small portable implementation. */
#define ROL32(v, n) (((v) << (n)) | ((v) >> (32 - (n))))
static void sha1_block(u32 h[5], const u8 *blk)
{
    u32 w[80], a, b, c, d, e, t;
    int i;
    for (i = 0; i < 16; i++) w[i] = nr_rd32be(blk + i * 4);
    for (i = 16; i < 80; i++) w[i] = ROL32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4];
    for (i = 0; i < 80; i++) {
        u32 f, k;
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        t = ROL32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = ROL32(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

void nr_sha1(const void *data, size_t len, u8 out[20])
{
    u32 h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    const u8 *p = (const u8 *)data;
    u8 tail[128];
    size_t full = len / 64, rem = len % 64, i, tl;
    u64 bits = (u64)len * 8;
    for (i = 0; i < full; i++) sha1_block(h, p + i * 64);
    memset(tail, 0, sizeof(tail));
    memcpy(tail, p + full * 64, rem);
    tail[rem] = 0x80;
    tl = (rem < 56) ? 64 : 128;
    for (i = 0; i < 8; i++) tail[tl - 1 - i] = (u8)(bits >> (8 * i));
    sha1_block(h, tail);
    if (tl == 128) sha1_block(h, tail + 64);
    for (i = 0; i < 5; i++) {
        out[i * 4 + 0] = (u8)(h[i] >> 24); out[i * 4 + 1] = (u8)(h[i] >> 16);
        out[i * 4 + 2] = (u8)(h[i] >> 8);  out[i * 4 + 3] = (u8)h[i];
    }
}

void nr_sha1_hex(const u8 d[20], char out[41])
{
    int i;
    for (i = 0; i < 20; i++) sprintf(out + i * 2, "%02x", d[i]);
    out[40] = 0;
}

int nr_strcasecmp(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void nr_strlcpy(char *dst, const char *src, size_t n)
{
    size_t l;
    if (!n) return;
    l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

#ifdef _WIN32
static wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
#endif

FILE *nr_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *wp = to_wide(path), *wm = to_wide(mode);
    FILE *f = (wp && wm) ? _wfopen(wp, wm) : NULL;
    free(wp);
    free(wm);
    return f;
#else
    return fopen(path, mode);
#endif
}

void nr_utf8_args(int *argc, char ***argv)
{
#ifdef _WIN32
    int n, i;
    LPWSTR *wa = CommandLineToArgvW(GetCommandLineW(), &n);
    char **out;
    if (!wa) return;
    if (n < 0) { LocalFree(wa); return; }
    out = (char **)calloc((size_t)n + 1, sizeof(char *));
    if (!out) { LocalFree(wa); return; }   /* keep the original (ANSI) argv */
    for (i = 0; i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, wa[i], -1, NULL, 0, NULL, NULL);
        out[i] = len > 0 ? (char *)malloc((size_t)len) : NULL;
        if (!out[i] || !WideCharToMultiByte(CP_UTF8, 0, wa[i], -1, out[i], len, NULL, NULL)) {
            while (i >= 0) free(out[i--]);
            free(out);
            LocalFree(wa);
            return;
        }
    }
    LocalFree(wa);
    *argc = n;
    *argv = out;
#else
    (void)argc; (void)argv;
#endif
}

bool nr_safe_relative_path(const char *base, const char *relative)
{
    char path[2048];
    const char *p = relative;
    size_t len;
    if (!base || !relative || !*relative || strlen(base) >= sizeof(path)) return false;
    strcpy(path, base);
    len = strlen(path);
    while (*p) {
        const char *end = strchr(p, '/');
        size_t n = end ? (size_t)(end-p) : strlen(p), j;
        if (!n || (n == 1 && *p == '.') || (n == 2 && p[0] == '.' && p[1] == '.') || len + n + 2 >= sizeof(path)) return false;
        for (j = 0; j < n; j++) if ((unsigned char)p[j] < 32 || strchr("\\:*?\"<>|", p[j])) return false;
        {
            char name[256];
            size_t stem = 0;
            if (n >= sizeof(name)) return false;
            while (stem < n && p[stem] != '.') { name[stem] = p[stem]; stem++; }
            name[stem] = 0;
            if (nr_strcasecmp(name, "CON") == 0 || nr_strcasecmp(name, "PRN") == 0 ||
                nr_strcasecmp(name, "AUX") == 0 || nr_strcasecmp(name, "NUL") == 0 || nr_strcasecmp(name, "CLOCK$") == 0 ||
                (stem == 4 && name[3] >= '1' && name[3] <= '9' &&
                 ((toupper((unsigned char)name[0]) == 'C' && toupper((unsigned char)name[1]) == 'O' && toupper((unsigned char)name[2]) == 'M') ||
                  (toupper((unsigned char)name[0]) == 'L' && toupper((unsigned char)name[1]) == 'P' && toupper((unsigned char)name[2]) == 'T')))) return false;
        }
        if (p[n-1] == '.' || p[n-1] == ' ') return false;
        path[len++] = '/';
        memcpy(path+len, p, n); len += n; path[len] = 0;
#ifdef _WIN32
        {
            wchar_t *w = to_wide(path);
            DWORD attr = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
            DWORD error = GetLastError();
            free(w);
            if (attr == INVALID_FILE_ATTRIBUTES) {
                if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return false;
            } else if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) return false;
        }
#else
        {
            struct stat st;
            if (lstat(path, &st) == 0) { if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return false; }
            else if (errno != ENOENT) return false;
        }
#endif
        if (!end) break;
        p = end+1;
        if (!*p) return false;
    }
    return true;
}

bool nr_file_exists(const char *path)
{
#ifdef _WIN32
    wchar_t *w = to_wide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && !S_ISDIR(st.st_mode);
#endif
}

bool nr_is_dir(const char *path)
{
#ifdef _WIN32
    wchar_t *w = to_wide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* size of an open file (64-bit), position left at the start; -1 on error */
long long nr_file_size_fp(FILE *f)
{
    long long sz;
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0) return -1;
    sz = _ftelli64(f);
    if (sz < 0 || _fseeki64(f, 0, SEEK_SET) != 0) return -1;
#else
    if (fseeko(f, 0, SEEK_END) != 0) return -1;
    sz = (long long)ftello(f);
    if (sz < 0 || fseeko(f, 0, SEEK_SET) != 0) return -1;
#endif
    return sz;
}

long long nr_file_size(const char *path)
{
    FILE *f = nr_fopen(path, "rb");
    long long sz;
    if (!f) return -1;
    sz = nr_file_size_fp(f);
    fclose(f);
    return sz;
}

/* remove() with a UTF-8 path (remove() takes the ANSI code page on Windows) */
bool nr_remove(const char *path)
{
#ifdef _WIN32
    wchar_t *w = to_wide(path);
    bool ok = w && _wremove(w) == 0;
    free(w);
    return ok;
#else
    return remove(path) == 0;
#endif
}

/* Renames 'from' to 'to' only if 'to' does not exist yet. */
bool nr_rename_noreplace(const char *from, const char *to)
{
#ifdef _WIN32
    wchar_t *wf = to_wide(from), *wt = to_wide(to);
    BOOL ok = (wf && wt) ? MoveFileExW(wf, wt, MOVEFILE_WRITE_THROUGH) : FALSE;   /* no REPLACE_EXISTING */
    free(wf); free(wt);
    return ok != 0;
#else
    if (link(from, to) == 0) return unlink(from) == 0;
    if (errno == EEXIST) return false;
    /* file systems without hard links: best effort */
    if (nr_file_exists(to) || nr_is_dir(to)) return false;
    return rename(from, to) == 0;
#endif
}

/* reads a whole open stream (closed here) of at most 'limit' bytes */
static long read_stream(FILE *f, u8 **out, size_t limit);

long nr_read_file_limited(const char *path, u8 **out, size_t limit)
{
    FILE *f = nr_fopen(path, "rb");
    *out = NULL;
    if (!f) return -1;
    return read_stream(f, out, limit);
}

/* Opens base/rel for reading so that the file that is read is the one that
 * nr_safe_relative_path() accepted: no component may be swapped for a link
 * between the check and the read.
 *  - POSIX: every component is opened with openat(O_NOFOLLOW) from the
 *    previous directory descriptor; the last one must be a regular file.
 *  - Windows: the file is opened first without FILE_SHARE_DELETE and without
 *    following a reparse point; while it is open neither it nor any folder
 *    above it can be renamed, so checking the path afterwards is final. */
static FILE *open_under(const char *base, const char *rel)
{
    if (!nr_safe_relative_path(base, rel)) return NULL;
#ifdef _WIN32
    {
        char full[2100];
        wchar_t *w;
        HANDLE h;
        BY_HANDLE_FILE_INFORMATION info;
        int fd;
        FILE *f;
        size_t i;
        if ((size_t)snprintf(full, sizeof(full), "%s/%s", base, rel) >= sizeof(full)) return NULL;
        for (i = 0; full[i]; i++) if (full[i] == '/') full[i] = '\\';
        w = to_wide(full);
        if (!w) return NULL;
        h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        free(w);
        if (h == INVALID_HANDLE_VALUE) return NULL;
        if (GetFileType(h) != FILE_TYPE_DISK || !GetFileInformationByHandle(h, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) ||
            !nr_safe_relative_path(base, rel)) {
            CloseHandle(h);
            return NULL;
        }
        fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
        if (fd < 0) { CloseHandle(h); return NULL; }
        f = _fdopen(fd, "rb");
        if (!f) _close(fd);
        return f;
    }
#else
    {
        char *copy = (char *)malloc(strlen(rel) + 1), *part, *slash;
        int dfd, fd;
        struct stat st;
        FILE *f;
        if (!copy) return NULL;
        strcpy(copy, rel);
        dfd = open(base, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd < 0) { free(copy); return NULL; }
        part = copy;
        while ((slash = strchr(part, '/')) != NULL) {
            int nfd;
            *slash = 0;
            nfd = openat(dfd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            close(dfd);
            if (nfd < 0) { free(copy); return NULL; }
            dfd = nfd;
            part = slash + 1;
        }
        /* O_NONBLOCK: a FIFO put in place of the file must not block the open */
        fd = openat(dfd, part, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        close(dfd);
        free(copy);
        if (fd < 0) return NULL;
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); return NULL; }
        f = fdopen(fd, "rb");
        if (!f) close(fd);
        return f;
    }
#endif
}

long nr_read_file_under(const char *base, const char *rel, u8 **out, size_t limit)
{
    FILE *f = open_under(base, rel);
    *out = NULL;
    if (!f) { errno = EACCES; return -1; }
    return read_stream(f, out, limit);
}

static long read_stream(FILE *f, u8 **out, size_t limit)
{
    long long size;
    long sz;
    u8 *buf;
    *out = NULL;
    size = nr_file_size_fp(f);
    if (size < 0) { fclose(f); errno = EIO; return -1; }
    /* the result is a long: larger files are refused (2 GiB on Windows) */
    if ((unsigned long long)size > (unsigned long long)limit || (unsigned long long)size >= (unsigned long long)LONG_MAX ||
        (unsigned long long)size >= (unsigned long long)SIZE_MAX) { fclose(f); errno = EFBIG; return -1; }
    sz = (long)size;
    buf = (u8 *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); errno = ENOMEM; return -1; }
    if (sz && fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); fclose(f); errno = EIO; return -1; }
    buf[sz] = 0;
    fclose(f);
    *out = buf;
    return sz;
}

long nr_read_file(const char *path, u8 **out)
{
    return nr_read_file_limited(path, out, SIZE_MAX - 1);
}

bool nr_write_file_atomic(const char *path, const void *data, size_t len)
{
    bool ok = false;
#ifdef _WIN32
    wchar_t *dest = to_wide(path), *tmp;
    size_t n;
    HANDLE h = INVALID_HANDLE_VALUE;
    unsigned attempt;
    if (!dest) return false;
    {
        DWORD attr = GetFileAttributesW(dest);
        /* like the POSIX version: only plain files are replaced (a link would
         * be replaced by a file instead of updating its target) */
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))) {
            free(dest);
            return false;
        }
    }
    n = wcslen(dest);
    if (n > 32000) { free(dest); return false; }
    tmp = (wchar_t *)malloc((n + 48) * sizeof(*tmp));
    if (!tmp) { free(dest); return false; }
    for (attempt = 0; attempt < 128; attempt++) {
        swprintf(tmp, n + 48, L"%ls.tmp.%lu.%u", dest, (unsigned long)GetCurrentProcessId(), attempt);
        h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_EXISTS) break;
    }
    if (h != INVALID_HANDLE_VALUE) {
        size_t at = 0;
        ok = true;
        while (at < len) {
            DWORD wrote, chunk = (DWORD)((len-at) > 1048576 ? 1048576 : len-at);
            if (!WriteFile(h, (const char *)data+at, chunk, &wrote, NULL) || wrote != chunk) { ok = false; break; }
            at += wrote;
        }
        if (!FlushFileBuffers(h)) ok = false;
        if (!CloseHandle(h)) ok = false;
        if (ok) ok = MoveFileExW(tmp, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok) DeleteFileW(tmp);
    }
    free(tmp); free(dest);
#else
    size_t n = strlen(path);
    char *tmp;
    int fd;
    FILE *f;
    struct stat st;
    bool exists;
    if (n > SIZE_MAX - 12) return false;
    exists = lstat(path, &st) == 0;
    if ((exists && !S_ISREG(st.st_mode)) || (!exists && errno != ENOENT)) return false;
    tmp = (char *)malloc(n + 12);
    if (!tmp) return false;
    memcpy(tmp, path, n);
    memcpy(tmp+n, ".tmp.XXXXXX", 12);
    fd = mkstemp(tmp);
    if (fd < 0) { free(tmp); return false; }
    /* mkstemp creates 0600: keep the mode of the file being replaced, or give
     * a new file the mode open() would (0666 minus the umask) */
    {
        mode_t mask = umask(0);
        umask(mask);
        if (fchmod(fd, exists ? (st.st_mode & 0777) : (0666 & ~mask)) != 0) { close(fd); unlink(tmp); free(tmp); return false; }
    }
    f = fdopen(fd, "wb");
    if (!f) { close(fd); unlink(tmp); free(tmp); return false; }
    ok = fwrite(data, 1, len, f) == len;
    if (fflush(f) != 0 || fsync(fd) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) unlink(tmp);
    else {
        /* make the rename itself durable */
        char *dir = (char *)malloc(n + 2), *slash;
        if (dir) {
            memcpy(dir, path, n + 1);
            slash = strrchr(dir, '/');
            if (slash == dir) slash[1] = 0;
            else if (slash) *slash = 0;
            else { dir[0] = '.'; dir[1] = 0; }
            fd = open(dir, O_RDONLY);
            if (fd >= 0) { (void)fsync(fd); close(fd); }
            free(dir);
        }
    }
    free(tmp);
#endif
    return ok;
}

bool nr_write_file(const char *path, const void *data, size_t len)
{
    FILE *f = nr_fopen(path, "wb");
    bool ok;
    if (!f) return false;
    ok = fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0) ok = false;
    return ok;
}

int nr_list_dir(const char *dir, nr_dir_fn fn, void *user)
{
    int n = 0;
#ifdef _WIN32
    char pat[4100];
    wchar_t *w;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if ((size_t)snprintf(pat, sizeof(pat), "%s\\*", dir) >= sizeof(pat)) return -1;
    w = to_wide(pat);
    if (!w) return -1;
    h = FindFirstFileW(w, &fd);
    free(w);
    if (h == INVALID_HANDLE_VALUE) return -1;
    do {
        char name[MAX_PATH * 4];   /* cFileName holds at most MAX_PATH UTF-16 units */
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof(name), NULL, NULL)) continue;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        fn(user, name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
        n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return -1;
    while ((e = readdir(d)) != NULL) {
        char full[2048];
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        nr_path_join(full, sizeof(full), dir, e->d_name);
        fn(user, e->d_name, nr_is_dir(full));
        n++;
    }
    closedir(d);
#endif
    return n;
}

void nr_exe_dir(char *out, size_t n)
{
    char *s;
    out[0] = 0;
#ifdef _WIN32
    {
        DWORD cap = 1024, len = 0;
        wchar_t *w = NULL;
        while (cap <= 32768) {
            wchar_t *nw = (wchar_t *)realloc(w, cap * sizeof(wchar_t));
            if (!nw) { free(w); return; }
            w = nw;
            len = GetModuleFileNameW(NULL, w, cap);
            if (!len) { free(w); return; }
            if (len < cap) break;
            cap *= 2;
        }
        if (cap > 32768) { free(w); return; }
        if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL)) out[0] = 0;
        free(w);
        if (!out[0]) return;
    }
#else
    {
        ssize_t len = readlink("/proc/self/exe", out, n - 1);
        if (len <= 0) { out[0] = 0; return; }
        out[len] = 0;
    }
#endif
    s = strrchr(out, '/');
#ifdef _WIN32
    { char *b = strrchr(out, '\\'); if (b && (!s || b > s)) s = b; }
#endif
    if (s) *s = 0; else out[0] = 0;
}

void nr_path_join(char *out, size_t n, const char *dir, const char *name)
{
    size_t l = strlen(dir);
    if (!l) { nr_strlcpy(out, name, n); return; }
    if (dir[l - 1] == '/' || dir[l - 1] == '\\') snprintf(out, n, "%s%s", dir, name);
#ifdef _WIN32
    else snprintf(out, n, "%s\\%s", dir, name);
#else
    else snprintf(out, n, "%s/%s", dir, name);
#endif
}

const char *nr_path_basename(const char *path)
{
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *s = !a ? b : !b ? a : (a > b ? a : b);
    return s ? s + 1 : path;
}

bool nr_mkdir(const char *path)
{
#ifdef _WIN32
    wchar_t *w = to_wide(path);
    BOOL ok = w ? CreateDirectoryW(w, NULL) : FALSE;
    free(w);
    /* ERROR_ALREADY_EXISTS is also returned when a FILE has that name */
    return ok || (GetLastError() == ERROR_ALREADY_EXISTS && nr_is_dir(path));
#else
    return mkdir(path, 0755) == 0 || nr_is_dir(path);
#endif
}

/* monotonic clock in nanoseconds (measurements only) */
u64 nr_time_ns(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (u64)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000u + (u64)ts.tv_nsec;
#endif
}

/* CPU time used by this process (user + kernel), nanoseconds */
u64 nr_process_cpu_ns(void)
{
#ifdef _WIN32
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    return ((((u64)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((u64)u.dwHighDateTime << 32) | u.dwLowDateTime)) * 100u;
#else
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (u64)ts.tv_sec * 1000000000u + (u64)ts.tv_nsec;
#endif
}
