#if defined(__linux__)
#include <fcntl.h>
#include <sys/syscall.h>
#endif
/* FlatFLAC Native C11 I/O, Metadata, RFC 1321 MD5, In-Process libFLAC Verifier, and Atomic File Ops */
#include "flatflac_io.h"

#include <ctype.h>
#include <immintrin.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#endif

/* =========================================================================
 * Timing & Signal/Tmp Registry
 * ========================================================================= */
double ff_now_sec(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq = {0};
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static volatile int g_aborted = 0;
#define MAX_TMPS 128
static char *g_tmps[MAX_TMPS];
static int g_tmp_cnt = 0;
#ifdef _WIN32
static CRITICAL_SECTION g_tmp_cs;
static int g_tmp_cs_init = 0;
static void tmp_lock(void) {
    if (!g_tmp_cs_init) { InitializeCriticalSection(&g_tmp_cs); g_tmp_cs_init = 1; }
    EnterCriticalSection(&g_tmp_cs);
}
static void tmp_unlock(void) { LeaveCriticalSection(&g_tmp_cs); }
#else
static pthread_mutex_t g_tmp_mtx = PTHREAD_MUTEX_INITIALIZER;
static void tmp_lock(void) { pthread_mutex_lock(&g_tmp_mtx); }
static void tmp_unlock(void) { pthread_mutex_unlock(&g_tmp_mtx); }
#endif

int ff_is_aborted(void) { return g_aborted; }

#ifdef _WIN32
static wchar_t *utf8_to_wide_long(const char *utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)(n + 16) * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    /* Convert '/' to '\' and prepend \\?\ if long absolute path */
    for (int i = 0; w[i]; i++) if (w[i] == L'/') w[i] = L'\\';
    size_t len = wcslen(w);
    if (len >= 240 && wcsncmp(w, L"\\\\?\\", 4) != 0) {
        if (len >= 2 && w[1] == L':') {
            memmove(w + 4, w, (len + 1) * sizeof(wchar_t));
            memcpy(w, L"\\\\?\\", 4 * sizeof(wchar_t));
        } else if (len >= 2 && w[0] == L'\\' && w[1] == L'\\') {
            wchar_t *u = (wchar_t *)malloc((len + 10) * sizeof(wchar_t));
            if (u) {
                memcpy(u, L"\\\\?\\UNC\\", 8 * sizeof(wchar_t));
                memcpy(u + 8, w + 2, (len - 1) * sizeof(wchar_t));
                free(w);
                return u;
            }
        }
    }
    return w;
}
static void unlink_utf8(const char *p) {
    wchar_t *w = utf8_to_wide_long(p);
    if (w) { DeleteFileW(w); free(w); }
}
#else
static void unlink_utf8(const char *p) { unlink(p); }
#endif

static void register_tmp(const char *p) {
    tmp_lock();
    if (g_tmp_cnt < MAX_TMPS) {
        size_t l = strlen(p) + 1;
        char *cp = (char *)malloc(l);
        if (cp) { memcpy(cp, p, l); g_tmps[g_tmp_cnt++] = cp; }
    }
    tmp_unlock();
}

static void unregister_tmp(const char *p) {
    tmp_lock();
    for (int i = 0; i < g_tmp_cnt; i++) {
        if (strcmp(g_tmps[i], p) == 0) {
            free(g_tmps[i]);
            g_tmps[i] = g_tmps[--g_tmp_cnt];
            break;
        }
    }
    tmp_unlock();
}

void ff_cleanup_registered_tmps(void) {
    tmp_lock();
    for (int i = 0; i < g_tmp_cnt; i++) {
        unlink_utf8(g_tmps[i]);
        free(g_tmps[i]);
    }
    g_tmp_cnt = 0;
    tmp_unlock();
}

#ifdef _WIN32
static BOOL WINAPI win_ctrl_handler(DWORD type) {
    (void)type;
    g_aborted = 1;
    ff_cleanup_registered_tmps();
    fprintf(stderr, "\nflatflac: interrupted, cleaned temporary files.\n");
    ExitProcess(4);
    return TRUE;
}
#else
static void posix_sig_handler(int sig) {
    (void)sig;
    g_aborted = 1;
    ff_cleanup_registered_tmps();
    _exit(4);
}
#endif

void ff_install_signal_handlers(void) {
#ifdef _WIN32
    SetConsoleCtrlHandler(win_ctrl_handler, TRUE);
#else
    signal(SIGINT, posix_sig_handler);
    signal(SIGTERM, posix_sig_handler);
#endif
}

/* =========================================================================
 * Dynamic libFLAC Stream Decoder Binding (matches libFLAC 1.4/1.5 C ABI)
 * ========================================================================= */
typedef int (*dec_read_cb_t)(const void *, uint8_t *, size_t *, void *);
typedef int (*dec_write_cb_t)(const void *, const void *, const int32_t *const[], void *);
typedef void (*dec_meta_cb_t)(const void *, const void *, void *);
typedef void (*dec_err_cb_t)(const void *, int, void *);

/* FLAC__FrameHeader layout (guaranteed stable libFLAC C ABI):
 * uint32_t blocksize, sample_rate, channels, channel_assignment, bits_per_sample, number_type ... */
typedef struct {
    uint32_t blocksize;
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t channel_assignment;
    uint32_t bits_per_sample;
} FlacFrameHeaderPrefix;

typedef struct {
    int type;       /* 0 = STREAMINFO */
    int is_last;
    uint32_t length;
    /* union starts at offset 12 (or 16 on 64-bit due to uint64_t total_samples inside StreamInfo!) */
    /* We extract exact geometry from FlacFrameHeaderPrefix + parsed raw STREAMINFO bytes to be 100% ABI-safe! */
} FlacMetaPrefix;

typedef void *(*fn_dec_new_t)(void);
typedef void (*fn_dec_del_t)(void *);
typedef int (*fn_dec_set_md5_t)(void *, int);
typedef int (*fn_dec_init_stream_t)(void *, dec_read_cb_t, void *, void *, void *, void *, dec_write_cb_t, dec_meta_cb_t, dec_err_cb_t, void *);
typedef int (*fn_dec_proc_all_t)(void *);
typedef int (*fn_dec_fin_t)(void *);

static struct {
    int ready;
    fn_dec_new_t dec_new;
    fn_dec_del_t dec_del;
    fn_dec_set_md5_t set_md5;
    fn_dec_init_stream_t init_stream;
    fn_dec_proc_all_t proc_all;
    fn_dec_fin_t finish;
} g_dec = {0};

int ff_io_init_libflac(const char *dll_path) {
    if (g_dec.ready) return 0;
#ifdef _WIN32
    HMODULE h = NULL;
    if (dll_path && dll_path[0]) h = LoadLibraryA(dll_path);
    if (!h) h = LoadLibraryA("libFLAC.dll");
    if (!h) h = LoadLibraryA("libFLAC-8.dll");
    if (!h) return -1;
    #define LSYM(f, s, t) g_dec.f = (t)GetProcAddress(h, s); if (!g_dec.f) return -2;
#else
    void *h = NULL;
    if (dll_path && dll_path[0]) h = dlopen(dll_path, RTLD_NOW | RTLD_LOCAL);
    const char *so_cands[] = { "libFLAC.so.14", "libFLAC.so.12", "libFLAC.so.11", "libFLAC.so.8", "libFLAC.so", NULL };
    for (int i = 0; !h && so_cands[i]; i++) h = dlopen(so_cands[i], RTLD_NOW | RTLD_LOCAL);
    if (!h) return -1;
    #define LSYM(f, s, t) g_dec.f = (t)dlsym(h, s); if (!g_dec.f) return -2;
#endif
    LSYM(dec_new, "FLAC__stream_decoder_new", fn_dec_new_t);
    LSYM(dec_del, "FLAC__stream_decoder_delete", fn_dec_del_t);
    LSYM(set_md5, "FLAC__stream_decoder_set_md5_checking", fn_dec_set_md5_t);
    LSYM(init_stream, "FLAC__stream_decoder_init_stream", fn_dec_init_stream_t);
    LSYM(proc_all, "FLAC__stream_decoder_process_until_end_of_stream", fn_dec_proc_all_t);
    LSYM(finish, "FLAC__stream_decoder_finish", fn_dec_fin_t);
    #undef LSYM
    g_dec.ready = 1;
    return 0;
}

/* =========================================================================
 * File Helpers (UTF-8 -> Windows UTF-16 \\?\ long path)
 * ========================================================================= */
int ff_file_exists(const char *utf8_path) {
#ifdef _WIN32
    wchar_t *w = utf8_to_wide_long(utf8_path);
    if (!w) return 0;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return (attr != INVALID_FILE_ATTRIBUTES);
#else
    struct stat st;
    return stat(utf8_path, &st) == 0;
#endif
}

int ff_is_directory(const char *utf8_path) {
#ifdef _WIN32
    wchar_t *w = utf8_to_wide_long(utf8_path);
    if (!w) return 0;
    DWORD attr = GetFileAttributesW(w);
    free(w);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
#else
    struct stat st;
    return stat(utf8_path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

int ff_same_file(const char *a, const char *b) {
#ifdef _WIN32
    wchar_t *wa = utf8_to_wide_long(a), *wb = utf8_to_wide_long(b);
    if (!wa || !wb) { free(wa); free(wb); return 0; }
    HANDLE ha = CreateFileW(wa, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    HANDLE hb = CreateFileW(wb, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wa); free(wb);
    int same = 0;
    if (ha != INVALID_HANDLE_VALUE && hb != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION ia, ib;
        if (GetFileInformationByHandle(ha, &ia) && GetFileInformationByHandle(hb, &ib)) {
            same = (ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber &&
                    ia.nFileIndexHigh == ib.nFileIndexHigh &&
                    ia.nFileIndexLow == ib.nFileIndexLow);
        }
    }
    if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
    if (hb != INVALID_HANDLE_VALUE) CloseHandle(hb);
    return same;
#else
    struct stat sa, sb;
    if (stat(a, &sa) != 0 || stat(b, &sb) != 0) return 0;
    return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}

static int mkdir_recursive_utf8(const char *dir) {
    if (!dir || !*dir) return 0;
    if (ff_is_directory(dir)) return 0;
    char *copy = (char *)malloc(strlen(dir) + 1);
    if (!copy) return -1;
    strcpy(copy, dir);
    for (char *p = copy + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char saved = *p;
            *p = 0;
            if (strlen(copy) > 0 && !(strlen(copy) == 2 && copy[1] == ':')) {
#ifdef _WIN32
                wchar_t *w = utf8_to_wide_long(copy);
                if (w) { CreateDirectoryW(w, NULL); free(w); }
#else
                mkdir(copy, 0755);
#endif
            }
            *p = saved;
        }
    }
#ifdef _WIN32
    wchar_t *w = utf8_to_wide_long(copy);
    if (w) { CreateDirectoryW(w, NULL); free(w); }
#else
    mkdir(copy, 0755);
#endif
    int ok = ff_is_directory(copy) ? 0 : -1;
    free(copy);
    return ok;
}

int ff_ensure_parent_dir(const char *utf8_path) {
    const char *s1 = strrchr(utf8_path, '/');
    const char *s2 = strrchr(utf8_path, '\\');
    const char *sep = (s1 > s2) ? s1 : s2;
    if (!sep || sep == utf8_path) return 0;
    size_t len = (size_t)(sep - utf8_path);
    char *parent = (char *)malloc(len + 1);
    if (!parent) return -1;
    memcpy(parent, utf8_path, len);
    parent[len] = 0;
    int rc = mkdir_recursive_utf8(parent);
    free(parent);
    return rc;
}

int ff_read_whole_file(const char *utf8_path, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL; *out_len = 0;
    if (strcmp(utf8_path, "-") == 0) {
#ifdef _WIN32
        _setmode(_fileno(stdin), _O_BINARY);
#endif
        size_t cap = 4 * 1024 * 1024, sz = 0;
        uint8_t *buf = (uint8_t *)malloc(cap);
        if (!buf) return -1;
        for (;;) {
            if (sz + 1024 * 1024 > cap) {
                cap *= 2;
                uint8_t *nb = (uint8_t *)realloc(buf, cap);
                if (!nb) { free(buf); return -1; }
                buf = nb;
            }
            size_t n = fread(buf + sz, 1, 1024 * 1024, stdin);
            sz += n;
            if (n < 1024 * 1024) break;
        }
        *out_buf = buf; *out_len = sz;
        return (sz > 0) ? 0 : -2;
    }
#ifdef _WIN32
    wchar_t *w = utf8_to_wide_long(utf8_path);
    if (!w) return -1;
    FILE *f = _wfopen(w, L"rb");
    free(w);
#else
    FILE *f = fopen(utf8_path, "rb");
#endif
    if (!f) return -1;
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END);
    int64_t fsz = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
#else
    fseeko(f, 0, SEEK_END);
    int64_t fsz = ftello(f);
    fseeko(f, 0, SEEK_SET);
#endif
    if (fsz <= 0 || fsz > (int64_t)(2ULL << 30)) { fclose(f); return -2; }
    uint8_t *buf = (uint8_t *)malloc((size_t)fsz);
    if (!buf) { fclose(f); return -3; }
    size_t got = fread(buf, 1, (size_t)fsz, f);
    fclose(f);
    if (got != (size_t)fsz) { free(buf); return -4; }
    *out_buf = buf; *out_len = (size_t)fsz;
    return 0;
}

int ff_write_file_atomic(const char *utf8_path, const uint8_t *data, size_t len, int overwrite, char *err_buf, size_t err_cap) {
    if (strcmp(utf8_path, "-") == 0) {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        size_t w = fwrite(data, 1, len, stdout);
        fflush(stdout);
        if (w != len) { snprintf(err_buf, err_cap, "stdout write failed"); return 4; }
        return 0;
    }
    if (ff_ensure_parent_dir(utf8_path) != 0) {
        snprintf(err_buf, err_cap, "Cannot create parent directory for %s", utf8_path);
        return 4;
    }
    static volatile long seq = 0;
#ifdef _WIN32
    long id = InterlockedIncrement(&seq);
    unsigned long pid = GetCurrentProcessId();
#else
    long id = __atomic_add_fetch(&seq, 1, __ATOMIC_RELAXED);
    unsigned long pid = (unsigned long)getpid();
#endif
    size_t tlen = strlen(utf8_path) + 64;
    char *tmp_path = (char *)malloc(tlen);
    if (!tmp_path) return 4;
    snprintf(tmp_path, tlen, "%s.flatflac-%lu-%ld.tmp", utf8_path, pid, id);
    register_tmp(tmp_path);

#ifdef _WIN32
    wchar_t *wt = utf8_to_wide_long(tmp_path);
    FILE *f = wt ? _wfopen(wt, L"wb") : NULL;
#else
    FILE *f = fopen(tmp_path, "wb");
#endif
    if (!f) {
        snprintf(err_buf, err_cap, "Cannot open temp file for writing: %s", tmp_path);
        unregister_tmp(tmp_path);
#ifdef _WIN32
        free(wt);
#endif
        free(tmp_path);
        return 4;
    }
    size_t wrote = fwrite(data, 1, len, f);
    int failed = fflush(f) != 0;
#ifdef _WIN32
    failed |= _commit(_fileno(f)) != 0;
#else
    failed |= fsync(fileno(f)) != 0;
#endif
    failed |= fclose(f) != 0;
    if (failed || wrote != len) {
        unlink_utf8(tmp_path);
        unregister_tmp(tmp_path);
#ifdef _WIN32
        free(wt);
#endif
        free(tmp_path);
        snprintf(err_buf, err_cap, "Short write / disk full on %s", utf8_path);
        return 4;
    }

#ifdef _WIN32
    wchar_t *wd = utf8_to_wide_long(utf8_path);
    DWORD flags = MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0);
    BOOL ok = (wd && wt) ? MoveFileExW(wt, wd, flags) : FALSE;
    free(wt); free(wd);
    if (!ok) {
        unlink_utf8(tmp_path);
        unregister_tmp(tmp_path);
        free(tmp_path);
        snprintf(err_buf, err_cap, "Atomic rename failed for %s (already exists or locked)", utf8_path);
        return 4;
    }
#else
    if (!overwrite && ff_file_exists(utf8_path)) {
        unlink_utf8(tmp_path); unregister_tmp(tmp_path); free(tmp_path);
        snprintf(err_buf, err_cap, "Output already exists: %s", utf8_path);
        return 4;
    }
    if (overwrite) {
        if (rename(tmp_path, utf8_path) != 0) {
            unlink_utf8(tmp_path); unregister_tmp(tmp_path); free(tmp_path);
            snprintf(err_buf, err_cap, "Atomic rename failed for %s", utf8_path);
            return 4;
        }
    } else {
        if (link(tmp_path, utf8_path) == 0) {
            unlink_utf8(tmp_path);
        } else if (errno == EEXIST) {
            unlink_utf8(tmp_path); unregister_tmp(tmp_path); free(tmp_path);
            snprintf(err_buf, err_cap, "Output already exists: %s", utf8_path);
            return 4;
        } else if (errno == EPERM || errno == EOPNOTSUPP || errno == EXDEV) {
            /* Never fall back to a replacing rename after an existence check. */
            int moved = 0;
#if defined(__linux__) && defined(SYS_renameat2)
            moved = syscall(SYS_renameat2, AT_FDCWD, tmp_path, AT_FDCWD, utf8_path,
                            1u /* RENAME_NOREPLACE */) == 0;
#endif
            if (!moved) {
                unlink_utf8(tmp_path); unregister_tmp(tmp_path); free(tmp_path);
                snprintf(err_buf, err_cap, "Atomic rename failed for %s", utf8_path);
                return 4;
            }
        } else {
            unlink_utf8(tmp_path); unregister_tmp(tmp_path); free(tmp_path);
            snprintf(err_buf, err_cap, "Atomic commit failed for %s", utf8_path);
            return 4;
        }
    }
#endif
    unregister_tmp(tmp_path);
    free(tmp_path);
    return 0;
}

/* =========================================================================
 * Metadata Helpers & RFC 1321 MD5
 * ========================================================================= */
void ff_meta_free(FlacMetaList *m) {
    if (!m) return;
    for (int i = 0; i < m->count; i++) free(m->blocks[i].data);
    free(m->blocks);
    m->blocks = NULL; m->count = 0; m->cap = 0;
}

void ff_audio_free(AudioInput *a) {
    if (!a) return;
    free(a->pcm); a->pcm = NULL;
    free(a->raw_flac_stdin); a->raw_flac_stdin = NULL;
    ff_meta_free(&a->meta);
}

static int meta_push(FlacMetaList *m, uint8_t type, const uint8_t *data, uint32_t len) {
    if (m->count >= m->cap) {
        int nc = m->cap ? m->cap * 2 : 8;
        FlacMetaBlock *nb = (FlacMetaBlock *)realloc(m->blocks, (size_t)nc * sizeof(FlacMetaBlock));
        if (!nb) return -1;
        m->blocks = nb; m->cap = nc;
    }
    uint8_t *cp = (uint8_t *)malloc(len ? len : 1);
    if (!cp) return -1;
    if (len) memcpy(cp, data, len);
    m->blocks[m->count].type = type;
    m->blocks[m->count].data = cp;
    m->blocks[m->count].len = len;
    m->count++;
    return 0;
}

static int parse_flac_meta_buf(const uint8_t *buf, size_t len, FlacMetaList *out, size_t *audio_off) {
    if (len < 42 || memcmp(buf, "fLaC", 4) != 0) return -1;
    size_t pos = 4;
    while (pos + 4 <= len) {
        uint8_t h0 = buf[pos];
        int is_last = (h0 & 0x80) != 0;
        uint8_t bt = h0 & 0x7F;
        uint32_t blen = ((uint32_t)buf[pos + 1] << 16) | ((uint32_t)buf[pos + 2] << 8) | buf[pos + 3];
        pos += 4;
        if (pos + blen > len) return -2;
        if (meta_push(out, bt, buf + pos, blen) != 0) return -3;
        pos += blen;
        if (is_last) break;
    }
    if (out->count == 0 || out->blocks[0].type != 0 || out->blocks[0].len != 34) return -4;
    if (audio_off) *audio_off = pos;
    return 0;
}

/* Pure C RFC 1321 MD5 */
typedef struct { uint32_t s[4]; uint64_t cnt; uint8_t buf[64]; } Md5Ctx;
static const uint32_t MD5_K[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
    0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
    0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
    0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
    0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
    0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
    0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
    0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391
};
static const uint32_t MD5_S[64] = {
    7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
    4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
};
static inline uint32_t rotl32(uint32_t x, uint32_t n) { return (x << n) | (x >> (32 - n)); }
static void md5_block(Md5Ctx *c, const uint8_t b[64]) {
    uint32_t M[16];
    memcpy(M, b, 64);
    uint32_t A = c->s[0], B = c->s[1], C = c->s[2], D = c->s[3];
    for (uint32_t i = 0; i < 64; i++) {
        uint32_t F, g;
        if (i < 16)      { F = (B & C) | ((~B) & D); g = i; }
        else if (i < 32) { F = (D & B) | ((~D) & C); g = (5 * i + 1) & 15; }
        else if (i < 48) { F = B ^ C ^ D;            g = (3 * i + 5) & 15; }
        else             { F = C ^ (B | (~D));       g = (7 * i) & 15; }
        uint32_t tmp = D; D = C; C = B;
        B = B + rotl32(A + F + MD5_K[i] + M[g], MD5_S[i]);
        A = tmp;
    }
    c->s[0] += A; c->s[1] += B; c->s[2] += C; c->s[3] += D;
}
static void md5_init(Md5Ctx *c) {
    c->s[0] = 0x67452301u; c->s[1] = 0xefcdab89u; c->s[2] = 0x98badcfeu; c->s[3] = 0x10325476u; c->cnt = 0;
}
static void md5_update(Md5Ctx *c, const uint8_t *p, size_t n) {
    size_t idx = (size_t)(c->cnt & 63);
    c->cnt += n;
    if (idx) {
        size_t take = 64 - idx;
        if (take > n) take = n;
        memcpy(c->buf + idx, p, take);
        p += take; n -= take; idx += take;
        if (idx == 64) md5_block(c, c->buf);
    }
    while (n >= 64) { md5_block(c, p); p += 64; n -= 64; }
    if (n) memcpy(c->buf, p, n);
}
static void md5_final(Md5Ctx *c, uint8_t out[16]) {
    uint64_t bits = c->cnt * 8;
    uint8_t pad = 0x80;
    md5_update(c, &pad, 1);
    uint8_t z = 0;
    while ((c->cnt & 63) != 56) md5_update(c, &z, 1);
    md5_update(c, (const uint8_t *)&bits, 8);
    memcpy(out, c->s, 16);
}

void ff_md5_bytes(const uint8_t *data, size_t size, uint8_t out[16]) {
    Md5Ctx c;
    md5_init(&c);
    md5_update(&c, data, size);
    md5_final(&c, out);
}

void ff_md5_pcm(const int32_t *pcm, int32_t frames, int32_t channels, int32_t bits, uint8_t out16[16]) {
    Md5Ctx c; md5_init(&c);
    int bps = bits / 8;
    int64_t total = (int64_t)frames * channels;
    uint8_t chunk[32768];
    int64_t i = 0;
    while (i < total) {
        size_t pos = 0;
        while (i < total && pos + (size_t)bps <= sizeof(chunk)) {
            int32_t v = pcm[i++];
            chunk[pos++] = (uint8_t)(v & 0xFF);
            chunk[pos++] = (uint8_t)((v >> 8) & 0xFF);
            if (bps == 3) chunk[pos++] = (uint8_t)((v >> 16) & 0xFF);
        }
        md5_update(&c, chunk, pos);
    }
    md5_final(&c, out16);
}

/* =========================================================================
 * Audio Decoders: In-Memory libFLAC, WAV/WAVEX, AIFF
 * ========================================================================= */
typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t pos;
    int32_t *pcm;
    int64_t frames_cap;
    int64_t frames_got;
    int64_t expected_frames;
    int32_t sample_rate;
    int32_t bits;
    int32_t channels;
    int err;
} MemFlacDec;

static int mem_read_cb(const void *dec, uint8_t *buffer, size_t *bytes, void *cd) {
    (void)dec;
    MemFlacDec *d = (MemFlacDec *)cd;
    if (d->pos >= d->len) { *bytes = 0; return 1; /* END_OF_STREAM */ }
    size_t rem = d->len - d->pos;
    if (*bytes > rem) *bytes = rem;
    memcpy(buffer, d->buf + d->pos, *bytes);
    d->pos += *bytes;
    return 0; /* CONTINUE */
}

static int mem_write_cb(const void *dec, const void *frame, const int32_t *const buffer[], void *cd) {
    (void)dec;
    MemFlacDec *d = (MemFlacDec *)cd;
    const FlacFrameHeaderPrefix *hdr = (const FlacFrameHeaderPrefix *)frame;
    if ((d->channels && (int)hdr->channels != d->channels) ||
        (d->bits && (int)hdr->bits_per_sample != d->bits) ||
        (d->sample_rate && (int)hdr->sample_rate != d->sample_rate) ||
        d->frames_got + hdr->blocksize > INT32_MAX) {
        d->err = -10;
        return 1;
    }
    if (d->frames_got == 0) {
        d->sample_rate = (int32_t)hdr->sample_rate;
        d->channels = (int32_t)hdr->channels;
        d->bits = (int32_t)hdr->bits_per_sample;
    }
    uint32_t bs = hdr->blocksize;
    int ch = (int)hdr->channels;
    if (ch < 1 || ch > 2) { d->err = -10; return 1; }
    if (d->frames_got + bs > d->frames_cap) {
        int64_t nc = d->frames_cap ? d->frames_cap * 2 : 65536;
        while (nc < d->frames_got + bs) nc *= 2;
        int32_t *np = (int32_t *)realloc(d->pcm, (size_t)(nc * ch) * sizeof(int32_t));
        if (!np) { d->err = -11; return 1; }
        d->pcm = np; d->frames_cap = nc;
    }
    int32_t *dst = d->pcm + d->frames_got * ch;
    if (ch == 2) {
        const int32_t *c0 = buffer[0], *c1 = buffer[1];
        for (uint32_t i = 0; i < bs; i++) { dst[2 * i] = c0[i]; dst[2 * i + 1] = c1[i]; }
    } else {
        memcpy(dst, buffer[0], (size_t)bs * sizeof(int32_t));
    }
    d->frames_got += bs;
    return 0;
}

static void mem_err_cb(const void *dec, int status, void *cd) {
    (void)dec;
    MemFlacDec *d = (MemFlacDec *)cd;
    /* Allow benign trailing ID3v1/APEv2 bytes after all STREAMINFO samples decoded cleanly */
    if (status == 0 && d->expected_frames > 0 && d->frames_got >= d->expected_frames) return;
    d->err = -20;
}

int decode_flac_mem(const uint8_t *buf, size_t len, AudioInput *out, char *err_buf, size_t err_cap) {
    if (!g_dec.ready) { snprintf(err_buf, err_cap, "libFLAC decoder not initialized"); return 4; }
    if (len < 42 || memcmp(buf,"fLaC",4) || parse_flac_meta_buf(buf, len, &out->meta, NULL) != 0) {
        snprintf(err_buf, err_cap, "Invalid FLAC metadata header");
        return 2;
    }
    if (!out->meta.count || out->meta.blocks[0].type != 0 || out->meta.blocks[0].len != 34) return 2;
    const uint8_t *si = out->meta.blocks[0].data;
    uint32_t sr = ((uint32_t)si[10] << 12) | ((uint32_t)si[11] << 4) | ((uint32_t)si[12] >> 4);
    int ch = ((si[12] >> 1) & 7) + 1;
    int bps = (((si[12] & 1) << 4) | (si[13] >> 4)) + 1;
    uint64_t total_s = (((uint64_t)(si[13] & 0x0F)) << 32) | ((uint64_t)si[14] << 24) |
                       ((uint64_t)si[15] << 16) | ((uint64_t)si[16] << 8) | si[17];
    if ((bps != 16 && bps != 24) || (ch != 1 && ch != 2) || (sr != 44100 && sr != 48000 && sr != 96000)) {
        snprintf(err_buf, err_cap, "Unsupported FLAC format: %d-bit %dch %u Hz (expected 16/24-bit 1/2ch at 44.1/48/96 kHz)", bps, ch, sr);
        return 2;
    }
    MemFlacDec md = {0};
    md.buf = buf; md.len = len;
    md.channels = ch; md.bits = bps; md.sample_rate = (int32_t)sr;
    md.expected_frames = (int64_t)total_s;
    if (total_s > 0 && total_s < (1ULL << 29)) {
        md.pcm = (int32_t *)malloc((size_t)(total_s * (uint64_t)ch) * sizeof(int32_t));
        if (md.pcm) md.frames_cap = (int64_t)total_s;
    }
    void *dec = g_dec.dec_new();
    if (!dec) { free(md.pcm); snprintf(err_buf, err_cap, "FLAC decoder alloc failed"); return 4; }
    g_dec.set_md5(dec, 0);
    int ok = (g_dec.init_stream(dec, mem_read_cb, NULL, NULL, NULL, NULL, mem_write_cb, NULL, mem_err_cb, &md) == 0)
             && g_dec.proc_all(dec);
    g_dec.finish(dec);
    g_dec.dec_del(dec);
    int complete_with_trailing = (md.expected_frames > 0 && md.frames_got >= md.expected_frames && md.err == 0);
    if ((total_s && md.frames_got != (int64_t)total_s) || (!ok && !complete_with_trailing) || md.err != 0 || md.frames_got <= 0) {
        free(md.pcm);
        snprintf(err_buf, err_cap, "FLAC decode failed (corrupt stream)");
        return 2;
    }
    out->pcm = md.pcm;
    out->frames = (int32_t)md.frames_got;
    out->sample_rate = (int32_t)sr;
    out->bits = bps;
    out->channels = ch;
    out->is_flac_source = 1;
    return 0;
}

static inline uint16_t rd_u16_le(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd_u32_le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint16_t rd_u16_be(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t rd_u32_be(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static int decode_wav_mem(const uint8_t *buf, size_t len, AudioInput *out, char *err_buf, size_t err_cap) {
    if (len < 44 || memcmp(buf, "RIFF", 4) != 0 || memcmp(buf + 8, "WAVE", 4) != 0) return 2;
    size_t pos = 12;
    int have_fmt = 0, fmt_tag = 0, ch = 0, bps = 0;
    uint32_t sr = 0;
    const uint8_t *data_p = NULL;
    size_t data_sz = 0;
    while (pos + 8 <= len) {
        const uint8_t *id = buf + pos;
        uint32_t csz = rd_u32_le(buf + pos + 4);
        pos += 8;
        if (pos + csz > len) csz = (uint32_t)(len - pos);
        if (memcmp(id, "fmt ", 4) == 0 && csz >= 16) {
            fmt_tag = rd_u16_le(buf + pos);
            ch = rd_u16_le(buf + pos + 2);
            sr = rd_u32_le(buf + pos + 4);
            bps = rd_u16_le(buf + pos + 14);
            if (fmt_tag == 0xFFFE && csz >= 40) {
                fmt_tag = rd_u16_le(buf + pos + 24); /* KSDATAFORMAT_SUBTYPE_PCM = 1 */
            }
            have_fmt = 1;
        } else if (memcmp(id, "data", 4) == 0) {
            data_p = buf + pos; data_sz = csz;
        }
        pos += csz + (csz & 1);
    }
    if (!have_fmt || !data_p || fmt_tag != 1 || (bps != 16 && bps != 24) || (ch != 1 && ch != 2) ||
        (sr != 44100 && sr != 48000 && sr != 96000)) {
        snprintf(err_buf, err_cap, "Unsupported WAV format: tag=%d %d-bit %dch %u Hz", fmt_tag, bps, ch, sr);
        return 2;
    }
    int frame_b = ch * (bps / 8);
    int64_t nf = (int64_t)(data_sz / (size_t)frame_b);
    if (nf <= 0 || nf >= (1LL << 29)) { snprintf(err_buf, err_cap, "Empty/oversized WAV"); return 2; }
    int32_t *pcm = (int32_t *)malloc((size_t)(nf * ch) * sizeof(int32_t));
    if (!pcm) return 4;
    int64_t tot = nf * ch;
    if (bps == 16) {
        for (int64_t i = 0; i < tot; i++) {
            int16_t v = (int16_t)rd_u16_le(data_p + i * 2);
            pcm[i] = (int32_t)v;
        }
    } else {
        for (int64_t i = 0; i < tot; i++) {
            const uint8_t *q = data_p + i * 3;
            int32_t v = (int32_t)((uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16));
            if (v & 0x800000) v |= ~0xFFFFFF;
            pcm[i] = v;
        }
    }
    out->pcm = pcm; out->frames = (int32_t)nf; out->sample_rate = (int32_t)sr; out->bits = bps; out->channels = ch;
    return 0;
}

static uint32_t rd_ieee80_sr(const uint8_t p[10]) {
    int exp = ((p[0] & 0x7F) << 8) | p[1];
    uint64_t mant = 0;
    for (int i = 2; i < 10; i++) mant = (mant << 8) | p[i];
    if (exp == 0 && mant == 0) return 0;
    double v = ldexp((double)mant, exp - 16383 - 63);
    return (uint32_t)(v + 0.5);
}

static int decode_aiff_mem(const uint8_t *buf, size_t len, AudioInput *out, char *err_buf, size_t err_cap) {
    if (len < 38 || memcmp(buf, "FORM", 4) != 0 || memcmp(buf + 8, "AIFF", 4) != 0) return 2;
    size_t pos = 12;
    int have_comm = 0, ch = 0, bps = 0;
    uint32_t sr = 0, nf = 0;
    const uint8_t *ssnd_p = NULL;
    size_t ssnd_sz = 0;
    while (pos + 8 <= len) {
        const uint8_t *id = buf + pos;
        uint32_t csz = rd_u32_be(buf + pos + 4);
        pos += 8;
        if (pos + csz > len) csz = (uint32_t)(len - pos);
        if (memcmp(id, "COMM", 4) == 0 && csz >= 18) {
            ch = rd_u16_be(buf + pos);
            nf = rd_u32_be(buf + pos + 2);
            bps = rd_u16_be(buf + pos + 6);
            sr = rd_ieee80_sr(buf + pos + 8);
            have_comm = 1;
        } else if (memcmp(id, "SSND", 4) == 0 && csz >= 8) {
            uint32_t off = rd_u32_be(buf + pos);
            if (8 + off <= csz) { ssnd_p = buf + pos + 8 + off; ssnd_sz = csz - 8 - off; }
        }
        pos += csz + (csz & 1);
    }
    if (!have_comm || !ssnd_p || (bps != 16 && bps != 24) || (ch != 1 && ch != 2) ||
        (sr != 44100 && sr != 48000 && sr != 96000) || nf == 0) {
        snprintf(err_buf, err_cap, "Unsupported AIFF format: %d-bit %dch %u Hz", bps, ch, sr);
        return 2;
    }
    size_t need = (size_t)nf * (size_t)ch * (size_t)(bps / 8);
    if (ssnd_sz < need) { snprintf(err_buf, err_cap, "Truncated AIFF SSND chunk"); return 2; }
    int32_t *pcm = (int32_t *)malloc((size_t)nf * (size_t)ch * sizeof(int32_t));
    if (!pcm) return 4;
    int64_t tot = (int64_t)nf * ch;
    if (bps == 16) {
        for (int64_t i = 0; i < tot; i++) pcm[i] = (int16_t)rd_u16_be(ssnd_p + i * 2);
    } else {
        for (int64_t i = 0; i < tot; i++) {
            const uint8_t *q = ssnd_p + i * 3;
            int32_t v = (int32_t)(((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2]);
            if (v & 0x800000) v |= ~0xFFFFFF;
            pcm[i] = v;
        }
    }
    out->pcm = pcm; out->frames = (int32_t)nf; out->sample_rate = (int32_t)sr; out->bits = bps; out->channels = ch;
    return 0;
}

int ff_read_audio(const char *utf8_path, AudioInput *out, char *err_buf, size_t err_cap) {
    memset(out, 0, sizeof(*out));
    uint8_t *raw = NULL;
    size_t raw_len = 0;
    int rc = ff_read_whole_file(utf8_path, &raw, &raw_len);
    if (rc != 0 || !raw || raw_len < 12) {
        free(raw);
        snprintf(err_buf, err_cap, "Cannot read audio input: %s", utf8_path);
        return 2;
    }
    out->orig_bytes = (int64_t)raw_len;
    int drc = 2;
    if (memcmp(raw, "fLaC", 4) == 0) {
        drc = decode_flac_mem(raw, raw_len, out, err_buf, err_cap);
        if (drc == 0 && strcmp(utf8_path, "-") == 0) {
            out->raw_flac_stdin = raw;
            out->raw_flac_stdin_len = raw_len;
            return 0;
        }
    } else if (memcmp(raw, "RIFF", 4) == 0 && memcmp(raw + 8, "WAVE", 4) == 0) {
        drc = decode_wav_mem(raw, raw_len, out, err_buf, err_cap);
    } else if (memcmp(raw, "FORM", 4) == 0 && memcmp(raw + 8, "AIFF", 4) == 0) {
        drc = decode_aiff_mem(raw, raw_len, out, err_buf, err_cap);
    } else {
        snprintf(err_buf, err_cap,
            "Unsupported container format (expected WAV/FLAC/AIFF 16/24-bit mono/stereo 44.1/48/96 kHz). "
            "Hint: ffmpeg -i \"%s\" -f flac - | flatflac - --auto balanced -o out.flac",
            utf8_path);
        drc = 2;
    }
    free(raw);
    if (drc != 0) ff_audio_free(out);
    return drc;
}

/* =========================================================================
 * Anti-Recompression Guard (tags + variable wasted_bits > 0; allows 16-in-24!)
 * ========================================================================= */
static int stristr_sub(const char *hay, size_t hlen, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen > hlen) return 0;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        size_t j = 0;
        while (j < nlen && tolower((unsigned char)hay[i + j]) == tolower((unsigned char)needle[j])) j++;
        if (j == nlen) return 1;
    }
    return 0;
}

static int ctz32_val(uint32_t v) {
    if (v == 0) return 32;
    int c = 0;
    while ((v & 1u) == 0) { v >>= 1; c++; }
    return c;
}

int ff_detect_recompression(const AudioInput *in, char *warn_buf, size_t warn_cap) {
    /* 1. VORBIS_COMMENT tag inspection */
    for (int i = 0; i < in->meta.count; i++) {
        if (in->meta.blocks[i].type != 4) continue;
        const uint8_t *p = in->meta.blocks[i].data;
        uint32_t len = in->meta.blocks[i].len;
        if (len < 8) continue;
        uint32_t vlen = rd_u32_le(p);
        if (4 + vlen + 4 > len) continue;
        if (stristr_sub((const char *)(p + 4), vlen, "flatflac") || stristr_sub((const char *)(p + 4), vlen, "lossywav")) {
            snprintf(warn_buf, warn_cap, "Input vendor indicates prior lossy preprocessing");
            return 1;
        }
        uint32_t pos = 4 + vlen;
        uint32_t cnt = rd_u32_le(p + pos); pos += 4;
        for (uint32_t k = 0; k < cnt && pos + 4 <= len; k++) {
            uint32_t cl = rd_u32_le(p + pos); pos += 4;
            if (pos + cl > len) break;
            const char *cs = (const char *)(p + pos);
            const char *eq = (const char *)memchr(cs, '=', cl);
            if (eq) {
                size_t kl = (size_t)(eq - cs);
                size_t vl = cl - kl - 1;
                const char *vs = eq + 1;
                int is_tag = (kl == 7 && stristr_sub(cs, 7, "ENCODER")) ||
                             (kl == 7 && stristr_sub(cs, 7, "COMMENT")) ||
                             (kl == 11 && stristr_sub(cs, 11, "DESCRIPTION"));
                if (is_tag && (stristr_sub(vs, vl, "flatflac") || stristr_sub(vs, vl, "lossywav"))) {
                    snprintf(warn_buf, warn_cap, "Input already tagged as FlatFLAC/lossyWAV");
                    return 1;
                }
            }
            pos += cl;
        }
    }
    /* 2. First 32 active 2048-sample frames: require wasted_bits > 0 AND frame-to-frame variation (min_wb != max_wb) */
    int nf = in->frames / 2048;
    if (nf > 32) nf = 32;
    if (nf < 4) return 0;
    int active = 0, wasted = 0, min_wb = 999, max_wb = -1;
    int ch = in->channels;
    for (int fi = 0; fi < nf; fi++) {
        const int32_t *seg = in->pcm + (int64_t)fi * 2048 * ch;
        uint32_t or_lr = 0, or_ms = 0;
        for (int t = 0; t < 2048; t++) {
            if (ch == 2) {
                int32_t l = seg[2 * t], r = seg[2 * t + 1];
                or_lr |= (uint32_t)(l < 0 ? -l : l) | (uint32_t)(r < 0 ? -r : r);
                int32_t m = (l + r) >> 1, d = l - r;
                or_ms |= (uint32_t)(m < 0 ? -m : m) | (uint32_t)(d < 0 ? -d : d);
            } else {
                int32_t v = seg[t];
                or_lr |= (uint32_t)(v < 0 ? -v : v);
            }
        }
        if (or_lr == 0) continue;
        active++;
        int tz = ctz32_val(or_lr);
        if (ch == 2 && or_ms != 0) {
            int tm = ctz32_val(or_ms);
            if (tm > tz) tz = tm;
        }
        if (tz < min_wb) min_wb = tz;
        if (tz > max_wb) max_wb = tz;
        if (tz > 0) wasted++;
    }
    if (active >= 4 && wasted >= (int)(active * 0.75) && min_wb != max_wb) {
        snprintf(warn_buf, warn_cap, "Variable wasted_bits detected across %d/%d leading frames (min=%d, max=%d)", wasted, active, min_wb, max_wb);
        return 1;
    }
    return 0;
}

/* =========================================================================
 * Variable-Blocksize SEEKTABLE + Metadata Splicer
 * ========================================================================= */
static void wr_u64_be(uint8_t *p, uint64_t v) {
    for (int i = 7; i >= 0; i--) { p[i] = (uint8_t)(v & 0xFF); v >>= 8; }
}
static void wr_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}

uint8_t *ff_build_seektable(const int32_t *frame_lens, const int32_t *frame_samples, int n_frames, int32_t fs, size_t *out_len) {
    *out_len = 0;
    if (n_frames <= 0 || fs <= 0) return NULL;
    uint8_t *pts = (uint8_t *)malloc((size_t)n_frames * 18);
    if (!pts) return NULL;
    size_t cnt = 0;
    uint64_t off = 0, smp = 0, next_s = 0;
    for (int i = 0; i < n_frames; i++) {
        if (smp >= next_s) {
            uint8_t *q = pts + cnt * 18;
            wr_u64_be(q, smp);
            wr_u64_be(q + 8, off);
            q[16] = (uint8_t)((frame_samples[i] >> 8) & 0xFF);
            q[17] = (uint8_t)(frame_samples[i] & 0xFF);
            cnt++;
            next_s = smp + (uint64_t)fs; /* ~1.0s seek interval */
        }
        off += (uint64_t)frame_lens[i];
        smp += (uint64_t)frame_samples[i];
    }
    *out_len = cnt * 18;
    return pts;
}

uint8_t *ff_inject_metadata(
    const uint8_t *enc_flac,
    size_t enc_len,
    const FlacMetaList *src_meta,
    int copy_metadata,
    const char *encoder_tag,
    const uint8_t *seektable_payload,
    size_t seektable_len,
    size_t *out_len
) {
    *out_len = 0;
    FlacMetaList enc_m = {0};
    size_t audio_off = 0;
    if (parse_flac_meta_buf(enc_flac, enc_len, &enc_m, &audio_off) != 0) {
        ff_meta_free(&enc_m);
        return NULL;
    }

    /* Extract vendor & comments from src_meta (if copy_metadata) or default */
    char *vendor = NULL;
    char **comments = NULL;
    int n_comm = 0, c_cap = 0;
    int has_src_vc = 0;

    if (copy_metadata && src_meta) {
        for (int i = 1; i < src_meta->count; i++) {
            if (src_meta->blocks[i].type == 4 && !has_src_vc) {
                const uint8_t *p = src_meta->blocks[i].data;
                uint32_t l = src_meta->blocks[i].len;
                if (l >= 8) {
                    uint32_t vl = rd_u32_le(p);
                    if (4 + vl + 4 <= l) {
                        vendor = (char *)malloc(vl + 1);
                        if (vendor) { memcpy(vendor, p + 4, vl); vendor[vl] = 0; }
                        uint32_t pos = 4 + vl;
                        uint32_t cnt = rd_u32_le(p + pos); pos += 4;
                        for (uint32_t k = 0; k < cnt && pos + 4 <= l; k++) {
                            uint32_t cl = rd_u32_le(p + pos); pos += 4;
                            if (pos + cl > l) break;
                            if (n_comm >= c_cap) { c_cap = c_cap ? c_cap * 2 : 16; comments = (char **)realloc(comments, (size_t)c_cap * sizeof(char *)); }
                            comments[n_comm] = (char *)malloc(cl + 1);
                            memcpy(comments[n_comm], p + pos, cl); comments[n_comm][cl] = 0;
                            n_comm++;
                            pos += cl;
                        }
                        has_src_vc = 1;
                    }
                }
            }
        }
    }
    if (!vendor) { vendor = (char *)malloc(16); strcpy(vendor, "FlatFLAC"); }

    /* Update ENCODER tag while preserving prior ENCODER as ENCODER_ORIG */
    if (encoder_tag && *encoder_tag) {
        int has_orig = 0;
        char *prior_enc = NULL;
        int w = 0;
        for (int i = 0; i < n_comm; i++) {
            char *eq = strchr(comments[i], '=');
            if (eq) {
                size_t kl = (size_t)(eq - comments[i]);
                if (kl == 12 && stristr_sub(comments[i], 12, "ENCODER_ORIG")) has_orig = 1;
                if (kl == 7 && stristr_sub(comments[i], 7, "ENCODER")) {
                    if (!prior_enc && eq[1]) {
                        prior_enc = (char *)malloc(strlen(eq + 1) + 1);
                        strcpy(prior_enc, eq + 1);
                    }
                    free(comments[i]);
                    continue;
                }
            }
            comments[w++] = comments[i];
        }
        n_comm = w;
        if (prior_enc && !has_orig) {
            if (n_comm >= c_cap) { c_cap = c_cap ? c_cap * 2 : 16; comments = (char **)realloc(comments, (size_t)c_cap * sizeof(char *)); }
            size_t sl = strlen(prior_enc) + 16;
            comments[n_comm] = (char *)malloc(sl);
            snprintf(comments[n_comm], sl, "ENCODER_ORIG=%s", prior_enc);
            n_comm++;
        }
        free(prior_enc);
        if (n_comm >= c_cap) { c_cap = c_cap ? c_cap * 2 : 16; comments = (char **)realloc(comments, (size_t)c_cap * sizeof(char *)); }
        size_t sl = strlen(encoder_tag) + 16;
        comments[n_comm] = (char *)malloc(sl);
        snprintf(comments[n_comm], sl, "ENCODER=%s", encoder_tag);
        n_comm++;
    }

    /* Encode VORBIS_COMMENT payload */
    uint8_t *vc_buf = NULL;
    size_t vc_len = 0;
    if (has_src_vc || (encoder_tag && *encoder_tag)) {
        size_t vlen = strlen(vendor);
        vc_len = 4 + vlen + 4;
        for (int i = 0; i < n_comm; i++) vc_len += 4 + strlen(comments[i]);
        vc_buf = (uint8_t *)malloc(vc_len);
        size_t p = 0;
        wr_u32_le(vc_buf + p, (uint32_t)vlen); p += 4;
        memcpy(vc_buf + p, vendor, vlen); p += vlen;
        wr_u32_le(vc_buf + p, (uint32_t)n_comm); p += 4;
        for (int i = 0; i < n_comm; i++) {
            size_t cl = strlen(comments[i]);
            wr_u32_le(vc_buf + p, (uint32_t)cl); p += 4;
            memcpy(vc_buf + p, comments[i], cl); p += cl;
        }
    }
    free(vendor);
    for (int i = 0; i < n_comm; i++) free(comments[i]);
    free(comments);

    /* Assemble ordered output block list */
    FlacMetaList out_m = {0};
    meta_push(&out_m, 0, enc_m.blocks[0].data, enc_m.blocks[0].len);
    if (seektable_payload && seektable_len > 0 && seektable_len < (1u << 24)) {
        meta_push(&out_m, 3, seektable_payload, (uint32_t)seektable_len);
    }
    if (vc_buf && vc_len < (1u << 24)) {
        meta_push(&out_m, 4, vc_buf, (uint32_t)vc_len);
    }
    free(vc_buf);
    if (copy_metadata && src_meta) {
        for (int i = 1; i < src_meta->count; i++) {
            uint8_t bt = src_meta->blocks[i].type;
            if ((bt == 2 || bt == 5 || bt == 6) && src_meta->blocks[i].len < (1u << 24)) {
                meta_push(&out_m, bt, src_meta->blocks[i].data, src_meta->blocks[i].len);
            }
        }
    }

    size_t audio_bytes = enc_len - audio_off;
    size_t total_len = 4 + audio_bytes;
    for (int i = 0; i < out_m.count; i++) total_len += 4 + out_m.blocks[i].len;
    uint8_t *res = (uint8_t *)malloc(total_len);
    if (!res) { ff_meta_free(&out_m); ff_meta_free(&enc_m); return NULL; }
    size_t op = 0;
    memcpy(res + op, "fLaC", 4); op += 4;
    for (int i = 0; i < out_m.count; i++) {
        uint8_t b0 = out_m.blocks[i].type | ((i == out_m.count - 1) ? 0x80 : 0x00);
        uint32_t bl = out_m.blocks[i].len;
        res[op++] = b0;
        res[op++] = (uint8_t)((bl >> 16) & 0xFF);
        res[op++] = (uint8_t)((bl >> 8) & 0xFF);
        res[op++] = (uint8_t)(bl & 0xFF);
        memcpy(res + op, out_m.blocks[i].data, bl);
        op += bl;
    }
    memcpy(res + op, enc_flac + audio_off, audio_bytes);
    op += audio_bytes;
    *out_len = op;
    ff_meta_free(&out_m);
    ff_meta_free(&enc_m);
    return res;
}

/* =========================================================================
 * In-Process libFLAC Decode Verification + Exact SNR / P01 / P10 / Clips
 * ========================================================================= */
static int cmp_dbl(const void *a, const void *b) {
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}

/* =========================================================================
 * Multi-Threaded AVX2+FMA3 Single-Pass Distortion + T_ijh Audit (~3-6 ms for 4-min 24b/48k!)
 * Computes exact SNR, SegSNR, P01, P10, worst512, weighted_d (alpha=0.8), new_clips, & T_ijh violations.
 * ========================================================================= */
typedef struct {
    const int32_t *orig_pcm;
    const int32_t *dec_pcm;
    int32_t frames;
    int32_t channels;
    int32_t bits;
    int sb_start;
    int sb_end;
    double *blk_snr_out; /* size = sb_end - sb_start */
    int n_act;
    double sig_tot;
    double err_tot;
    double wd_tot;
    double seg_sum;
    double worst512;
    int new_clips;
    int t_viols;
} AuditSlice;

static void audit_slice_run(AuditSlice *sl) {
    const int32_t lim_lo = -(1 << (sl->bits - 1));
    const int32_t lim_hi = (1 << (sl->bits - 1)) - 1;
    const double scale = (double)(1LL << (sl->bits - 1));
    const double scale2 = scale * scale;
    const double inv_scale2 = 1.0 / scale2;
    const double inv_sub_n = inv_scale2 / (double)(512 * sl->channels);
    const double t_floor = (sl->bits == 24) ? 16.0 : 1.0;

    double sig_tot = 0.0, err_tot = 0.0, wd_tot = 0.0, seg_sum = 0.0, worst512 = 999.0;
    int new_clips = 0, t_viols = 0, n_act = 0;

    const __m256i v_lim_hi = _mm256_set1_epi32(lim_hi);
    const __m256i v_lim_lo = _mm256_set1_epi32(lim_lo);

    for (int sb = sl->sb_start; sb < sl->sb_end; sb++) {
        int st = sb * 512;
        int cnt = sl->frames - st;
        if (cnt > 512) cnt = 512;
        int n_ints = cnt * sl->channels;
        const int32_t *op = sl->orig_pcm + (int64_t)st * sl->channels;
        const int32_t *dp = sl->dec_pcm  + (int64_t)st * sl->channels;

        double p0 = 0.0, p1 = 0.0, e_tot = 0.0;
        int32_t max_e0 = 0, max_e1 = 0;
        int i = 0;
        if (sl->channels == 2) {
            __m256d vp0 = _mm256_setzero_pd(), vp1 = _mm256_setzero_pd();
            __m256d ve0 = _mm256_setzero_pd(), ve1 = _mm256_setzero_pd();
            __m256i vme = _mm256_setzero_si256();
            for (; i + 4 <= cnt; i += 4) {
                __m256i vo = _mm256_loadu_si256((const __m256i *)(op + 2 * i));
                __m256i vd = _mm256_loadu_si256((const __m256i *)(dp + 2 * i));
                __m256i c_hi = _mm256_andnot_si256(_mm256_cmpgt_epi32(v_lim_hi, vd), _mm256_cmpgt_epi32(v_lim_hi, vo));
                __m256i c_lo = _mm256_andnot_si256(_mm256_cmpgt_epi32(vd, v_lim_lo), _mm256_cmpgt_epi32(vo, v_lim_lo));
                int cmask = _mm256_movemask_ps(_mm256_castsi256_ps(_mm256_or_si256(c_hi, c_lo)));
                if (cmask) new_clips += __builtin_popcount((unsigned)cmask);

                __m256i diff = _mm256_sub_epi32(vo, vd);
                vme = _mm256_max_epi32(vme, _mm256_abs_epi32(diff));

                __m256i so = _mm256_shuffle_epi32(vo, _MM_SHUFFLE(3, 1, 2, 0));
                __m128i lo_o = _mm256_castsi256_si128(so), hi_o = _mm256_extracti128_si256(so, 1);
                __m256d ol = _mm256_cvtepi32_pd(_mm_unpacklo_epi64(lo_o, hi_o));
                __m256d or_ = _mm256_cvtepi32_pd(_mm_unpackhi_epi64(lo_o, hi_o));
                vp0 = _mm256_fmadd_pd(ol, ol, vp0);
                vp1 = _mm256_fmadd_pd(or_, or_, vp1);

                __m256i sd = _mm256_shuffle_epi32(diff, _MM_SHUFFLE(3, 1, 2, 0));
                __m128i lo_d = _mm256_castsi256_si128(sd), hi_d = _mm256_extracti128_si256(sd, 1);
                __m256d dl = _mm256_cvtepi32_pd(_mm_unpacklo_epi64(lo_d, hi_d));
                __m256d dr = _mm256_cvtepi32_pd(_mm_unpackhi_epi64(lo_d, hi_d));
                ve0 = _mm256_fmadd_pd(dl, dl, ve0);
                ve1 = _mm256_fmadd_pd(dr, dr, ve1);
            }
            double t0a[4], t1a[4], e0a[4], e1a[4];
            _mm256_storeu_pd(t0a, vp0); _mm256_storeu_pd(t1a, vp1);
            _mm256_storeu_pd(e0a, ve0); _mm256_storeu_pd(e1a, ve1);
            p0 = (t0a[0] + t0a[1]) + (t0a[2] + t0a[3]);
            p1 = (t1a[0] + t1a[1]) + (t1a[2] + t1a[3]);
            e_tot = ((e0a[0] + e0a[1]) + (e0a[2] + e0a[3])) + ((e1a[0] + e1a[1]) + (e1a[2] + e1a[3]));
            int32_t mb[8]; _mm256_storeu_si256((__m256i *)mb, vme);
            for (int k = 0; k < 8; k += 2) {
                if (mb[k] > max_e0) max_e0 = mb[k];
                if (mb[k + 1] > max_e1) max_e1 = mb[k + 1];
            }
            for (; i < cnt; i++) {
                int32_t ol = op[2 * i], or_ = op[2 * i + 1], dl = dp[2 * i], dr = dp[2 * i + 1];
                if ((dl >= lim_hi && ol < lim_hi) || (dl <= lim_lo && ol > lim_lo)) new_clips++;
                if ((dr >= lim_hi && or_ < lim_hi) || (dr <= lim_lo && or_ > lim_lo)) new_clips++;
                int32_t el = abs(ol - dl), er = abs(or_ - dr);
                if (el > max_e0) max_e0 = el;
                if (er > max_e1) max_e1 = er;
                p0 += (double)ol * (double)ol; p1 += (double)or_ * (double)or_;
                e_tot += (double)el * (double)el + (double)er * (double)er;
            }
        } else {
            __m256d vp0 = _mm256_setzero_pd(), ve0 = _mm256_setzero_pd();
            __m256i vme = _mm256_setzero_si256();
            for (; i + 8 <= n_ints; i += 8) {
                __m256i vo = _mm256_loadu_si256((const __m256i *)(op + i));
                __m256i vd = _mm256_loadu_si256((const __m256i *)(dp + i));
                __m256i c_hi = _mm256_andnot_si256(_mm256_cmpgt_epi32(v_lim_hi, vd), _mm256_cmpgt_epi32(v_lim_hi, vo));
                __m256i c_lo = _mm256_andnot_si256(_mm256_cmpgt_epi32(vd, v_lim_lo), _mm256_cmpgt_epi32(vo, v_lim_lo));
                int cmask = _mm256_movemask_ps(_mm256_castsi256_ps(_mm256_or_si256(c_hi, c_lo)));
                if (cmask) new_clips += __builtin_popcount((unsigned)cmask);
                __m256i diff = _mm256_sub_epi32(vo, vd);
                vme = _mm256_max_epi32(vme, _mm256_abs_epi32(diff));
                __m256d o0 = _mm256_cvtepi32_pd(_mm256_castsi256_si128(vo));
                __m256d o1 = _mm256_cvtepi32_pd(_mm256_extracti128_si256(vo, 1));
                __m256d d0 = _mm256_cvtepi32_pd(_mm256_castsi256_si128(diff));
                __m256d d1 = _mm256_cvtepi32_pd(_mm256_extracti128_si256(diff, 1));
                vp0 = _mm256_fmadd_pd(o0, o0, _mm256_fmadd_pd(o1, o1, vp0));
                ve0 = _mm256_fmadd_pd(d0, d0, _mm256_fmadd_pd(d1, d1, ve0));
            }
            double t0a[4], e0a[4];
            _mm256_storeu_pd(t0a, vp0); _mm256_storeu_pd(e0a, ve0);
            p0 = (t0a[0] + t0a[1]) + (t0a[2] + t0a[3]);
            e_tot = (e0a[0] + e0a[1]) + (e0a[2] + e0a[3]);
            int32_t mb[8]; _mm256_storeu_si256((__m256i *)mb, vme);
            for (int k = 0; k < 8; k++) if (mb[k] > max_e0) max_e0 = mb[k];
            for (; i < n_ints; i++) {
                int32_t ox = op[i], dx = dp[i];
                if ((dx >= lim_hi && ox < lim_hi) || (dx <= lim_lo && ox > lim_lo)) new_clips++;
                int32_t ex = abs(ox - dx);
                if (ex > max_e0) max_e0 = ex;
                p0 += (double)ox * (double)ox;
                e_tot += (double)ex * (double)ex;
            }
        }

        double T0 = 0.05 * sqrt(p0 * (1.0 / 512.0)); if (T0 < t_floor) T0 = t_floor;
        double T1 = 0.05 * sqrt(p1 * (1.0 / 512.0)); if (T1 < t_floor) T1 = t_floor;
        if ((double)max_e0 > T0 + 1e-9 || (sl->channels == 2 && (double)max_e1 > T1 + 1e-9)) {
            for (int k = 0; k < cnt; k++) {
                if (sl->channels == 2) {
                    if ((double)abs(op[2 * k] - dp[2 * k]) > T0 + 1e-9) t_viols++;
                    if ((double)abs(op[2 * k + 1] - dp[2 * k + 1]) > T1 + 1e-9) t_viols++;
                } else {
                    if ((double)abs(op[k] - dp[k]) > T0 + 1e-9) t_viols++;
                }
            }
        }

        double p_sub = p0 + p1;
        sig_tot += p_sub;
        err_tot += e_tot;

        float s512_f = (float)(p_sub * inv_sub_n);
        double w_sb = pow((double)s512_f + 1e-7, -0.8);
        wd_tot += (e_tot * inv_sub_n) * w_sb;

        if (cnt == 512 && p_sub > (double)(512 * sl->channels) * 1e-6 * scale2) {
            double sn = 10.0 * log10((p_sub + 1e-18 * scale2) / (e_tot + 1e-18 * scale2));
            sl->blk_snr_out[n_act++] = sn;
            seg_sum += sn;
            if (sn < worst512) worst512 = sn;
        }
    }
    sl->n_act = n_act;
    sl->sig_tot = sig_tot;
    sl->err_tot = err_tot;
    sl->wd_tot = wd_tot;
    sl->seg_sum = seg_sum;
    sl->worst512 = worst512;
    sl->new_clips = new_clips;
    sl->t_viols = t_viols;
}

#ifdef _WIN32
static DWORD WINAPI audit_worker_th(LPVOID arg) { audit_slice_run((AuditSlice *)arg); return 0; }
#else
static void *audit_worker_th(void *arg) { audit_slice_run((AuditSlice *)arg); return NULL; }
#endif

void ff_audit_pcm_avx2(
    const int32_t *orig_pcm,
    const int32_t *dec_pcm,
    int32_t frames,
    int32_t channels,
    int32_t bits,
    int workers,
    DecodeAudit *out
) {
    double t0 = ff_now_sec();
    int n_512 = (frames + 511) / 512;
    double *blk_snr = (double *)malloc((size_t)(n_512 ? n_512 : 1) * sizeof(double));
    int nt = (n_512 >= 512 && workers > 1) ? (workers < 8 ? workers : 8) : 1;
    AuditSlice slices[8];
    memset(slices, 0, sizeof(slices));
    for (int t = 0; t < nt; t++) {
        int s0 = (t * n_512) / nt;
        int s1 = ((t + 1) * n_512) / nt;
        slices[t].orig_pcm = orig_pcm;
        slices[t].dec_pcm = dec_pcm;
        slices[t].frames = frames;
        slices[t].channels = channels;
        slices[t].bits = bits;
        slices[t].sb_start = s0;
        slices[t].sb_end = s1;
        slices[t].blk_snr_out = blk_snr + s0;
    }
    if (nt == 1) {
        audit_slice_run(&slices[0]);
    } else {
#ifdef _WIN32
        HANDLE ths[7];
        for (int t = 1; t < nt; t++) ths[t - 1] = CreateThread(NULL, 0, audit_worker_th, &slices[t], 0, NULL);
        audit_slice_run(&slices[0]);
        WaitForMultipleObjects((DWORD)(nt - 1), ths, TRUE, INFINITE);
        for (int t = 1; t < nt; t++) CloseHandle(ths[t - 1]);
#else
        pthread_t ths[7];
        for (int t = 1; t < nt; t++) pthread_create(&ths[t - 1], NULL, audit_worker_th, &slices[t]);
        audit_slice_run(&slices[0]);
        for (int t = 1; t < nt; t++) pthread_join(ths[t - 1], NULL);
#endif
    }

    double sig_tot = 0.0, err_tot = 0.0, wd_tot = 0.0, seg_sum = 0.0, worst512 = 999.0;
    int new_clips = 0, t_viols = 0, n_act = 0;
    for (int t = 0; t < nt; t++) {
        sig_tot += slices[t].sig_tot;
        err_tot += slices[t].err_tot;
        wd_tot += slices[t].wd_tot;
        seg_sum += slices[t].seg_sum;
        if (slices[t].worst512 < worst512) worst512 = slices[t].worst512;
        new_clips += slices[t].new_clips;
        t_viols += slices[t].t_viols;
        if (slices[t].n_act > 0) {
            if (blk_snr + n_act != slices[t].blk_snr_out)
                memmove(blk_snr + n_act, slices[t].blk_snr_out, (size_t)slices[t].n_act * sizeof(double));
            n_act += slices[t].n_act;
        }
    }

    out->exact = (err_tot == 0.0);
    out->snr_db = (err_tot > 0.0) ? (10.0 * log10(sig_tot / err_tot)) : 999.0;
    out->weighted_d = wd_tot;
    out->new_clips = new_clips;
    out->t_viol_samples = t_viols;
    if (n_act > 0 && err_tot > 0.0) {
        qsort(blk_snr, (size_t)n_act, sizeof(double), cmp_dbl);
        out->seg_snr_db = seg_sum / (double)n_act;
        out->p01_db = blk_snr[(int)(0.01 * (double)(n_act - 1))];
        out->p10_db = blk_snr[(int)(0.10 * (double)(n_act - 1))];
        out->worst512_db = worst512;
    } else {
        out->seg_snr_db = 999.0; out->p01_db = 999.0; out->p10_db = 999.0; out->worst512_db = 999.0;
    }
    free(blk_snr);
    out->audit_ms = (ff_now_sec() - t0) * 1000.0;
}

int ff_verify_and_score_flac(
    const uint8_t *flac_buf,
    size_t flac_len,
    const int32_t *orig_pcm,
    int32_t frames,
    int32_t channels,
    int32_t bits,
    int workers,
    DecodeAudit *out
) {
    memset(out, 0, sizeof(*out));
    if (!g_dec.ready) return -1;
    MemFlacDec md = {0};
    md.buf = flac_buf; md.len = flac_len;
    md.pcm = (int32_t *)malloc((size_t)((int64_t)frames * channels) * sizeof(int32_t));
    if (!md.pcm) return -2;
    md.frames_cap = frames;

    void *dec = g_dec.dec_new();
    if (!dec) { free(md.pcm); return -3; }
    g_dec.set_md5(dec, 1); /* Strict libFLAC CRC-8, CRC-16, AND STREAMINFO MD5 check */
    int ok = (g_dec.init_stream(dec, mem_read_cb, NULL, NULL, NULL, NULL, mem_write_cb, NULL, mem_err_cb, &md) == 0)
             && g_dec.proc_all(dec);
    int fin_ok = g_dec.finish(dec);
    g_dec.dec_del(dec);
    if (!ok || !fin_ok || md.err != 0 || md.frames_got != frames || md.channels != channels || md.bits != bits) {
        free(md.pcm);
        return -4;
    }

    out->ok = 1;
    out->md5_ok = 1;
    ff_audit_pcm_avx2(orig_pcm, md.pcm, frames, channels, bits, workers, out);
    free(md.pcm);
    return 0;
}

void ff_rollback_file(const char *path) { unlink_utf8(path); }
