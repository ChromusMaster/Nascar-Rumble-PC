#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3dcommon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d_common.h"
#include "../../common/paths.h"

/* ------------------------------------------------------------ compiler */

typedef HRESULT(WINAPI *pfn_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR,
                                        UINT, UINT, ID3DBlob **, ID3DBlob **);
static pfn_D3DCompile g_compile;

/* ------------------------------------------------------------ compiled programs kept on disk */

typedef struct { size_t size; u32 code[1]; } blob;

#define CACHE_MAGIC 0x3153524Eu     /* "NRS1": another number when the flags or the file change */
#define CACHE_HEAD 28               /* magic, size, SHA-1 of the code */
#define CACHE_FILES 800             /* above this the folder is emptied */
#define COMPILE_FLAGS (1u << 15)    /* OPTIMIZATION_LEVEL3 */

static blob *blob_new(const void *code, size_t size)
{
    blob *b = (blob *)malloc(sizeof(blob) + size);
    if (!b) return NULL;
    b->size = size;
    memcpy(b->code, code, size);
    return b;
}

static const char *cache_dir(void)
{
    static char dir[1100];
    static int state;       /* 0 not asked, 1 in use, -1 off */
    if (!state) {
        state = -1;
        if (!getenv("NR_NO_SHADER_CACHE") && nr_user_dir()[0]) {
            nr_path_join(dir, sizeof(dir), nr_user_dir(), "shaders");
            if (nr_is_dir(dir) || nr_mkdir(dir)) state = 1;
        }
    }
    return state > 0 ? dir : NULL;
}

/* the name says everything that decides the code */
static bool cache_path(char *out, size_t n, const char *dll, const char *src, const char *entry, const char *target)
{
    size_t l = strlen(src), h;
    char head[160], name[64], hex[41];
    u8 sum[20], *all;
    if (!cache_dir()) return false;
    snprintf(head, sizeof(head), "%08X %s %s %s %X\n", CACHE_MAGIC, dll, entry, target, COMPILE_FLAGS);
    h = strlen(head);
    all = (u8 *)malloc(h + l);
    if (!all) return false;
    memcpy(all, head, h);
    memcpy(all + h, src, l);
    nr_sha1(all, h + l, sum);
    free(all);
    nr_sha1_hex(sum, hex);
    snprintf(name, sizeof(name), "%s.bin", hex);
    nr_path_join(out, n, cache_dir(), name);
    return true;
}

static blob *cache_read(const char *path)
{
    u8 *d = NULL, sum[20];
    blob *b = NULL;
    long n;
    if (!nr_file_exists(path)) return NULL;
    n = nr_read_file_limited(path, &d, 4u << 20);
    if (n > CACHE_HEAD && nr_rd32(d) == CACHE_MAGIC && nr_rd32(d + 4) == (u32)(n - CACHE_HEAD)) {
        nr_sha1(d + CACHE_HEAD, (size_t)n - CACHE_HEAD, sum);
        if (memcmp(sum, d + 8, 20) == 0) b = blob_new(d + CACHE_HEAD, (size_t)n - CACHE_HEAD);
    }
    if (n >= 0) free(d);
    return b;      /* damaged: compiled again and replaced */
}

typedef struct { int n; bool empty; } sweep;
static void cache_file(void *user, const char *name, bool is_dir)
{
    sweep *s = (sweep *)user;
    size_t l = strlen(name);
    if (is_dir || l != 44 || strcmp(name + 40, ".bin") != 0) return;
    s->n++;
    if (s->empty) {
        char path[1200];
        nr_path_join(path, sizeof(path), cache_dir(), name);
        nr_remove(path);
    }
}

static void cache_write(const char *path, const blob *b)
{
    static bool swept;
    u8 *d = (u8 *)malloc(CACHE_HEAD + b->size);
    if (!d) return;
    if (!swept) {
        sweep s = { 0, false };
        swept = true;
        nr_list_dir(cache_dir(), cache_file, &s);
        if (s.n > CACHE_FILES) { s.empty = true; nr_list_dir(cache_dir(), cache_file, &s); }
    }
    nr_wr32(d, CACHE_MAGIC);
    nr_wr32(d + 4, (u32)b->size);
    nr_sha1(b->code, b->size, d + 8);
    memcpy(d + CACHE_HEAD, b->code, b->size);
    nr_write_file_atomic(path, d, CACHE_HEAD + b->size);     /* another program may be writing the same */
    free(d);
}

void *nr_d3d_compile(const char *src, const char *entry, const char *target, char *err, size_t errlen)
{
    static const char *dll;
    ID3DBlob *code = NULL, *msg = NULL;
    HRESULT hr;
    char path[1200];
    bool keep;
    blob *b;
    if (!g_compile) {
        static const char *const dlls[] = { "d3dcompiler_47.dll", "d3dcompiler_46.dll", "d3dcompiler_43.dll" };
        size_t i;
        for (i = 0; i < sizeof(dlls) / sizeof(dlls[0]) && !g_compile; i++) {
            HMODULE m = LoadLibraryA(dlls[i]);
            if (m) g_compile = (pfn_D3DCompile)(void *)GetProcAddress(m, "D3DCompile");
            dll = dlls[i];
        }
        if (!g_compile) {
            snprintf(err, errlen, "d3dcompiler_47.dll not found (install the DirectX runtime or update Windows)");
            return NULL;
        }
    }
    keep = cache_path(path, sizeof(path), dll, src, entry, target);
    if (keep && (b = cache_read(path)) != NULL) return b;
    hr = g_compile(src, strlen(src), "nrengine", NULL, NULL, entry, target, COMPILE_FLAGS, 0, &code, &msg);
    if (FAILED(hr)) {
        snprintf(err, errlen, "failed to compile %s (%s): %.400s", entry, target, msg ? (const char *)ID3D10Blob_GetBufferPointer(msg) : "?");
        if (msg) ID3D10Blob_Release(msg);
        if (code) ID3D10Blob_Release(code);
        return NULL;
    }
    if (msg) ID3D10Blob_Release(msg);
    b = blob_new(ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code));
    ID3D10Blob_Release(code);
    if (!b) { snprintf(err, errlen, "out of memory"); return NULL; }
    if (keep) cache_write(path, b);
    return b;
}

const void *nr_d3d_blob_ptr(void *b) { return ((const blob *)b)->code; }
size_t nr_d3d_blob_size(void *b) { return ((const blob *)b)->size; }
void nr_d3d_blob_release(void *b) { free(b); }
