/* FlatFLAC Native C11 Standalone CLI
 * Zero Python, Zero NumPy, Zero External SDKs — Single Native Binary for Windows x64 & Linux x86_64.
 * Hardware Backends (runtime dynamic load):
 *   - CPU AVX2 + FMA3 + BMI2 (always built-in, golden reference & multi-threaded audit)
 *   - Vulkan 1.1 Multi-Blocksize SPIR-V (embedded, dynamically loads vulkan-1.dll / libvulkan.so.1)
 *   - OpenCL 1.2 Multi-Blocksize (embedded, dynamically loads OpenCL.dll / libOpenCL.so.1)
 */
#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "flatflac_engine.h"
#include "flatflac_io.h"
#include "dualstream.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define FLATFLAC_VERSION "1.4.1"

/* =========================================================================
 * CLI Options & Help
 * ========================================================================= */
typedef struct {
    char *input_path;
    char *output_path;
    char *analyze_ref;     /* --analyze <ref_file>: fast AVX2 comparator mode */
    char *libflac_path;    /* optional --libflac <path> override */

    int dualstream;        /* --dualstream: also write reversible .flatflacc sidecar */
    char *correction_path; /* --correction <path>: explicit .flatflacc path */
    char *verify_pair_main;/* --verify-pair <main.flac>: verify main + .flatflacc pair */
    char *restore_main;    /* --restore <main.flac>: restore bit-exact lossless FLAC/WAV */

    int mode;              /* 0=bitrate, 2=snr */
    int mode_set;
    double target_snr_db;
    double target_bitrate_kbps;
    double max_bitrate_kbps;
    char mode_label[64];

    FfBackend backend;
    int device_index;
    int workers;
    int jobs;

    int recursive;
    int in_place;
    int skip_existing;
    int keep_smaller;
    int verify;
    int dry_run;
    int force;
    int copy_metadata;
    int write_encoder_tag;
    int use_joint;
    int use_lpc_cd;
    int equal_screen;
    int compat_fixed;
    int json_out;
    int quiet;
    int no_progress;
} CliOpts;

static void print_help(FILE *f) {
    fprintf(f,
        "FlatFLAC %s — Deterministic Zero-Weight RFC 9639 FLAC RDO Preprocessor (Native C11)\n"
        "Hardware Backends: CPU AVX2+FMA3 | Vulkan 1.1 SPIR-V (embedded) | OpenCL 1.2 (embedded)\n\n"
        "Usage:\n"
        "  flatflac <input> -o <output> [options]\n"
        "  flatflac <input> -o <output.flac> --dualstream [options]\n"
        "  flatflac --verify-pair <main.flac> [--correction <side.flatflacc>] [--json]\n"
        "  flatflac --restore <main.flac> [--correction <side.flatflacc>] -o <out.flac|out.wav> [-f] [--json]\n"
        "  flatflac <in_dir> -o <out_dir> --recursive [-j N] [options]\n"
        "  ffmpeg -i in.m4a -f flac - | flatflac - --auto balanced -o out.flac\n"
        "  flatflac <encoded.flac> --analyze <reference.flac> [--json]\n\n"
        "Quality & Bitrate Modes (mutually exclusive; default: --auto balanced):\n"
        "  --auto <preset>        Presets: compact (50 dB), balanced (55 dB), quality (60 dB)\n"
        "  --snr <dB>             Whole-track SNR floor in dB, actual SNR may be higher\n"
        "  --bitrate <kbps>       Core ceiling in kbps (42 bytes + frames; excludes tags and seek table)\n"
        "  --equal-screen         Wider candidate search (+/-3 indices); use cpu for paper runs\n"
        "  --max-bitrate <kbps>   Bitrate ceiling paired with --snr or --auto (zero-rework cap)\n"
        "  --compat               Compatibility mode: fixed 2048 blocksize (blocking_strategy=0,\n"
        "                         no variable-blocksize framing; alias: --fixed-blocksize)\n\n"
        "Hardware Acceleration:\n"
        "  --backend <mode>       auto | cpu | vulkan | opencl  (default: auto)\n"
        "  --device <idx>         GPU device index (default: 0)\n"
        "  --list-devices         Print detected CPU/Vulkan/OpenCL hardware as JSON and exit\n"
        "  -w, --workers <N>      Total CPU worker budget, shared by concurrent files (default: up to 8)\n\n"
        "DualStream Reversible Sidecar (default: OFF):\n"
        "  --dualstream           Emit standard lossy .flac + reversible .flatflacc sidecar\n"
        "                         (main file stays byte-exact; requires both files for lossless restore)\n"
        "  --correction <path>    Explicit .flatflacc sidecar path (default: <main_stem>.flatflacc)\n"
        "  --verify-pair <main>   Verify main .flac + .flatflacc (CRC-32 + SHA-256 + RFC 1321 MD5)\n"
        "  --restore <main>       Restore bit-exact lossless .flac (inherits tags/art) or .wav (-o)\n\n"
        "Batch, I/O & Safety:\n"
        "  -o, --output <path>    Output file, directory, or '-' for stdout\n"
        "  -r, --recursive        Recursively process directory preserving folder tree\n"
        "  -j, --jobs <N>         Concurrent files, capped by --workers (default: 1)\n"
        "  --in-place             Atomically replace source file(s) (incompatible with --dualstream)\n"
        "  --skip-existing        Skip when output file (or DualStream pair target) already exists\n"
        "  --keep-smaller         Keep original FLAC byte-exact if output is not smaller\n"
        "  --verify               In-process libFLAC CRC/MD5 decode + multi-threaded AVX2 audit\n"
        "  --analyze <ref>        Standalone multi-threaded AVX2+FMA3 distortion/T-bound auditor\n"
        "  --dry-run              Validate inputs without encoding or writing\n"
        "  -f, --force            Bypass recompression guard. DualStream never overwrites a pair\n"
        "  --no-metadata          Do not copy VORBIS_COMMENT / PICTURE / CUESHEET / APP blocks\n"
        "  --no-encoder-tag       Do not write ENCODER tag\n\n"
        "Logging & Diagnostics:\n"
        "  --json                 Emit machine-readable JSON (or NDJSON in batch mode) to stdout\n"
        "  -q, --quiet            Suppress non-error stderr messages\n"
        "  --no-progress          Disable progress lines\n"
        "  --libflac <path>       Explicit path to libFLAC.dll / libFLAC.so\n"
        "  --version              Show version and exit\n"
        "  -h, --help             Show this help\n\n"
        "Notes:\n"
        "  * Native inputs: 16/24-bit mono/stereo 44.1/48/96 kHz FLAC, WAV, AIFF (and stdin '-').\n"
        "  * Stdin '-' buffers the whole track before global RDO.\n"
        "  * Exit codes: 0=ok, 2=bad args/unsupported input, 3=encode/verify fail, 4=I/O, 5=partial batch.\n",
        FLATFLAC_VERSION
    );
}

static int get_cpu_count(void) {
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (si.dwNumberOfProcessors > 0) ? (int)si.dwNumberOfProcessors : 4;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return (n > 0) ? (int)n : 4;
#endif
}

/* Locate libFLAC near executable (Windows or Linux) before falling back to system loader */
static void find_default_libflac(char *out_buf, size_t cap) {
    out_buf[0] = 0;
#ifdef _WIN32
    wchar_t wexe[1024];
    DWORD len = GetModuleFileNameW(NULL, wexe, 1024);
    if (len > 0 && len < 1024) {
        char exe_u8[2048];
        WideCharToMultiByte(CP_UTF8, 0, wexe, -1, exe_u8, (int)sizeof(exe_u8), NULL, NULL);
        char *sl = strrchr(exe_u8, '\\');
        if (!sl) sl = strrchr(exe_u8, '/');
        if (sl) {
            *sl = 0;
            const char *rels[] = {
                "%s\\libFLAC.dll",
                "%s\\bin\\libFLAC.dll",
                "%s\\..\\libFLAC.dll",
                "%s\\..\\..\\..\\stage\\FlatFLAC\\bin\\libFLAC.dll",
                NULL
            };
            for (int i = 0; rels[i]; i++) {
                char cand[2048];
                snprintf(cand, sizeof(cand), rels[i], exe_u8);
                if (ff_file_exists(cand)) {
                    snprintf(out_buf, cap, "%s", cand);
                    return;
                }
            }
        }
    }
#else
    char exe_p[1024];
    ssize_t len = readlink("/proc/self/exe", exe_p, sizeof(exe_p) - 1);
    if (len > 0) {
        exe_p[len] = 0;
        char *sl = strrchr(exe_p, '/');
        if (sl) {
            *sl = 0;
            const char *rels[] = { "%s/libFLAC.so.14", "%s/libFLAC.so.12", "%s/libFLAC.so", NULL };
            for (int i = 0; rels[i]; i++) {
                char cand[1200];
                snprintf(cand, sizeof(cand), rels[i], exe_p);
                if (ff_file_exists(cand)) {
                    snprintf(out_buf, cap, "%s", cand);
                    return;
                }
            }
        }
    }
#endif
}

/* JSON string escaping */
static void fprint_json_str(FILE *f, const char *s) {
    fputc('"', f);
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            unsigned char c = *p;
            if (c == '"') fputs("\\\"", f);
            else if (c == '\\') fputs("\\\\", f);
            else if (c == '\b') fputs("\\b", f);
            else if (c == '\f') fputs("\\f", f);
            else if (c == '\n') fputs("\\n", f);
            else if (c == '\r') fputs("\\r", f);
            else if (c == '\t') fputs("\\t", f);
            else if (c < 0x20) fprintf(f, "\\u%04x", (unsigned)c);
            else fputc((int)c, f);
        }
    }
    fputc('"', f);
}

static int has_supported_audio_ext(const char *path) {
    if (ffds_is_corr_ext(path)) return 0;
    const char *dot = strrchr(path, '.');
    if (!dot) return 0;
    char ext[16];
    size_t i = 0;
    for (dot++; dot[i] && i < sizeof(ext) - 1; i++) ext[i] = (char)tolower((unsigned char)dot[i]);
    ext[i] = 0;
    return strcmp(ext, "flac") == 0 || strcmp(ext, "wav") == 0 ||
           strcmp(ext, "aiff") == 0 || strcmp(ext, "aif") == 0;
}

/* =========================================================================
 * Recursive Directory File List Collector (Windows UTF-16 & POSIX dirent)
 * ========================================================================= */
typedef struct {
    char **items;
    int count;
    int cap;
} StrVec;

static void sv_push(StrVec *v, const char *s) {
    if (v->count >= v->cap) {
        v->cap = v->cap ? v->cap * 2 : 64;
        v->items = (char **)realloc(v->items, (size_t)v->cap * sizeof(char *));
    }
    size_t l = strlen(s) + 1;
    v->items[v->count] = (char *)malloc(l);
    memcpy(v->items[v->count], s, l);
    v->count++;
}

static void sv_free(StrVec *v) {
    for (int i = 0; i < v->count; i++) free(v->items[i]);
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static int cmp_str_ptr(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void collect_dir_files(const char *dir_utf8, int recursive, StrVec *out) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, dir_utf8, -1, NULL, 0);
    if (n <= 0) return;
    wchar_t *pat = (wchar_t *)malloc((size_t)(n + 16) * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, dir_utf8, -1, pat, n);
    size_t wl = wcslen(pat);
    if (wl > 0 && pat[wl - 1] != L'\\' && pat[wl - 1] != L'/') wcscat(pat, L"\\*");
    else wcscat(pat, L"*");

    WIN32_FIND_DATAW fd;
    HANDLE hf = FindFirstFileW(pat, &fd);
    free(pat);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        char name_u8[1024];
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name_u8, (int)sizeof(name_u8), NULL, NULL);
        size_t dl = strlen(dir_utf8), nl = strlen(name_u8);
        char *full = (char *)malloc(dl + nl + 4);
        int has_sep = (dl > 0 && (dir_utf8[dl - 1] == '\\' || dir_utf8[dl - 1] == '/'));
        snprintf(full, dl + nl + 4, has_sep ? "%s%s" : "%s\\%s", dir_utf8, name_u8);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (recursive) collect_dir_files(full, recursive, out);
        } else {
            if (has_supported_audio_ext(full)) sv_push(out, full);
        }
        free(full);
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);
#else
    DIR *d = opendir(dir_utf8);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        size_t dl = strlen(dir_utf8), nl = strlen(de->d_name);
        char *full = (char *)malloc(dl + nl + 4);
        int has_sep = (dl > 0 && dir_utf8[dl - 1] == '/');
        snprintf(full, dl + nl + 4, has_sep ? "%s%s" : "%s/%s", dir_utf8, de->d_name);
        struct stat st;
        if (stat(full, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (recursive) collect_dir_files(full, recursive, out);
            } else if (S_ISREG(st.st_mode)) {
                if (has_supported_audio_ext(full)) sv_push(out, full);
            }
        }
        free(full);
    }
    closedir(d);
#endif
}

/* Map input path under root_in -> output path under root_out with .flac extension */
static char *map_batch_output_path(const char *in_file, const char *root_in, const char *root_out, int in_place) {
    if (in_place) {
        size_t l = strlen(in_file) + 8;
        char *out = (char *)malloc(l);
        const char *dot = strrchr(in_file, '.');
        const char *sep1 = strrchr(in_file, '/'), *sep2 = strrchr(in_file, '\\');
        const char *sep = (sep1 > sep2) ? sep1 : sep2;
        if (dot && (!sep || dot > sep)) {
            size_t stem = (size_t)(dot - in_file);
            memcpy(out, in_file, stem);
            strcpy(out + stem, ".flac");
        } else {
            snprintf(out, l, "%s.flac", in_file);
        }
        return out;
    }
    size_t rlen = strlen(root_in);
    while (rlen > 0 && (root_in[rlen - 1] == '/' || root_in[rlen - 1] == '\\')) rlen--;
    const char *rel = in_file + rlen;
    while (*rel == '/' || *rel == '\\') rel++;

    size_t olen = strlen(root_out);
    while (olen > 0 && (root_out[olen - 1] == '/' || root_out[olen - 1] == '\\')) olen--;

    const char *dot = strrchr(rel, '.');
    const char *sep1 = strrchr(rel, '/'), *sep2 = strrchr(rel, '\\');
    const char *sep = (sep1 > sep2) ? sep1 : sep2;
    size_t stem_len = (dot && (!sep || dot > sep)) ? (size_t)(dot - rel) : strlen(rel);

    size_t tot = olen + 1 + stem_len + 8;
    char *out = (char *)malloc(tot);
#ifdef _WIN32
    const char sep_c = '\\';
#else
    const char sep_c = '/';
#endif
    memcpy(out, root_out, olen);
    out[olen] = sep_c;
    memcpy(out + olen + 1, rel, stem_len);
    strcpy(out + olen + 1 + stem_len, ".flac");
    return out;
}

/* =========================================================================
 * Fast Multi-Threaded AVX2+FMA3 Standalone Analyzer Mode (--analyze <ref>)
 * ========================================================================= */
static int run_analyze_mode(const CliOpts *opt) {
    double t0 = ff_now_sec();
    AudioInput enc_in = {0}, ref_in = {0};
    char err[512] = {0};

    double td0 = ff_now_sec();
    int rc1 = ff_read_audio(opt->input_path, &enc_in, err, sizeof(err));
    if (rc1 != 0) {
        fprintf(stderr, "flatflac --analyze: failed to read %s: %s\n", opt->input_path, err);
        return rc1;
    }
    int rc2 = ff_read_audio(opt->analyze_ref, &ref_in, err, sizeof(err));
    if (rc2 != 0) {
        fprintf(stderr, "flatflac --analyze: failed to read reference %s: %s\n", opt->analyze_ref, err);
        ff_audio_free(&enc_in);
        return rc2;
    }
    double decode_ms = (ff_now_sec() - td0) * 1000.0;

    if (enc_in.frames != ref_in.frames || enc_in.channels != ref_in.channels ||
        enc_in.bits != ref_in.bits || enc_in.sample_rate != ref_in.sample_rate) {
        fprintf(stderr, "flatflac --analyze: geometry mismatch! input=%dx%dch %db/%dHz vs ref=%dx%dch %db/%dHz\n",
                enc_in.frames, enc_in.channels, enc_in.bits, enc_in.sample_rate,
                ref_in.frames, ref_in.channels, ref_in.bits, ref_in.sample_rate);
        ff_audio_free(&enc_in);
        ff_audio_free(&ref_in);
        return 2;
    }

    DecodeAudit au = {0};
    au.ok = 1; au.md5_ok = 1;
    ff_audit_pcm_avx2(ref_in.pcm, enc_in.pcm, ref_in.frames, ref_in.channels, ref_in.bits, opt->workers, &au);

    double dur_s = (double)ref_in.frames / (double)ref_in.sample_rate;
    double enc_kbps = (enc_in.orig_bytes > 0 && dur_s > 0.0) ? ((double)enc_in.orig_bytes * 8.0 / 1000.0 / dur_s) : 0.0;
    double ref_kbps = (ref_in.orig_bytes > 0 && dur_s > 0.0) ? ((double)ref_in.orig_bytes * 8.0 / 1000.0 / dur_s) : 0.0;
    double sav_pct = (ref_in.orig_bytes > 0 && enc_in.orig_bytes > 0)
                     ? (100.0 * (1.0 - (double)enc_in.orig_bytes / (double)ref_in.orig_bytes)) : 0.0;
    double tot_ms = (ff_now_sec() - t0) * 1000.0;
    double audit_rt = (au.audit_ms > 0.0) ? (dur_s / (au.audit_ms * 1e-3)) : 0.0;

    if (opt->json_out) {
        printf("{\"status\":\"ok\",\"mode\":\"analyze\",\"input\":");
        fprint_json_str(stdout, opt->input_path);
        printf(",\"reference\":");
        fprint_json_str(stdout, opt->analyze_ref);
        printf(",\"duration_s\":%.3f,\"sample_rate\":%d,\"bits\":%d,\"channels\":%d,"
               "\"input_bytes\":%lld,\"ref_bytes\":%lld,\"input_kbps\":%.2f,\"ref_kbps\":%.2f,\"savings_pct\":%.2f,"
               "\"md5_ok\":true,\"exact\":%s,\"snr_db\":%.4f,\"seg_snr_db\":%.4f,\"p01_db\":%.4f,\"p10_db\":%.4f,"
               "\"worst512_db\":%.4f,\"weighted_d\":%.8e,\"new_clips\":%d,\"t_viol_samples\":%d,"
               "\"decode_ms\":%.2f,\"audit_ms\":%.2f,\"total_ms\":%.2f,\"audit_rt\":%.1f}\n",
               dur_s, ref_in.sample_rate, ref_in.bits, ref_in.channels,
               (long long)enc_in.orig_bytes, (long long)ref_in.orig_bytes, enc_kbps, ref_kbps, sav_pct,
               au.exact ? "true" : "false", au.snr_db, au.seg_snr_db, au.p01_db, au.p10_db,
               au.worst512_db, au.weighted_d, au.new_clips, au.t_viol_samples,
               decode_ms, au.audit_ms, tot_ms, audit_rt);
    } else {
        printf("FlatFLAC AVX2+FMA3 Audit (%dch %db/%dHz, %.2fs):\n",
               ref_in.channels, ref_in.bits, ref_in.sample_rate, dur_s);
        printf("  Size    : %lld B (%.2f kbps) vs Ref %lld B (%.2f kbps)  [savings %.2f%%]\n",
               (long long)enc_in.orig_bytes, enc_kbps, (long long)ref_in.orig_bytes, ref_kbps, sav_pct);
        printf("  Quality : SNR=%.3f dB | SegSNR=%.3f dB | P10=%.3f dB | P01=%.3f dB | Worst512=%.3f dB\n",
               au.snr_db, au.seg_snr_db, au.p10_db, au.p01_db, au.worst512_db);
        printf("  Metrics : WeightedD=%.6e | NewClips=%d | T_ijh_Viol=%d | Exact=%s\n",
               au.weighted_d, au.new_clips, au.t_viol_samples, au.exact ? "YES" : "NO");
        printf("  Speed   : AVX2-audit=%.2f ms (%.0fx RT) | libFLAC-decode=%.1f ms | total=%.1f ms\n",
               au.audit_ms, audit_rt, decode_ms, tot_ms);
    }

    ff_audio_free(&enc_in);
    ff_audio_free(&ref_in);
    return (au.new_clips == 0 && au.t_viol_samples == 0) ? 0 : 3;
}

/* =========================================================================
 * DualStream Pair Verifier (--verify-pair <main.flac> [--correction <side>])
 * ========================================================================= */
static int run_verify_pair_mode(const CliOpts *opt) {
    double t0 = ff_now_sec();
    const char *main_path = opt->verify_pair_main;
    char *corr_owned = NULL;
    const char *corr_path = opt->correction_path;
    if (!corr_path || !corr_path[0]) {
        corr_owned = ffds_default_corr_path(main_path);
        if (!corr_owned) return 4;
        corr_path = corr_owned;
    }

    char err[512] = {0};
    AudioInput base_y = {0};
    int rc_rd = ff_read_audio(main_path, &base_y, err, sizeof(err));
    if (rc_rd != 0 || !base_y.is_flac_source) {
        if (rc_rd == 0) { snprintf(err, sizeof(err), "Main file is not a valid FLAC stream: %s", main_path); rc_rd = 2; }
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"verify_pair\",\"code\":%d,\"main\":", rc_rd);
            fprint_json_str(stdout, main_path);
            printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --verify-pair: %s\n", err);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return rc_rd;
    }

    uint8_t *corr_buf = NULL;
    size_t corr_len = 0;
    if (ff_read_whole_file(corr_path, &corr_buf, &corr_len) != 0 || !corr_buf) {
        snprintf(err, sizeof(err), "Cannot read correction file: %s", corr_path);
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"verify_pair\",\"code\":4,\"main\":");
            fprint_json_str(stdout, main_path);
            printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --verify-pair: %s\n", err);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return 4;
    }

    FfdsVerifyResult vres = {0};
    int rc_v = ffds_decode_and_verify(&base_y, corr_buf, corr_len, NULL, &vres);
    double tot_ms = (ff_now_sec() - t0) * 1000.0;
    double dur_s = (base_y.sample_rate > 0) ? ((double)base_y.frames / (double)base_y.sample_rate) : 0.0;
    uint64_t pair_bytes = (uint64_t)base_y.orig_bytes + (uint64_t)corr_len;

    if (opt->json_out) {
        printf("{\"status\":\"%s\",\"mode\":\"verify_pair\",\"code\":%d,\"main\":",
               vres.ok ? "ok" : "error", vres.ok ? 0 : 3);
        fprint_json_str(stdout, main_path);
        printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
        printf(",\"duration_s\":%.3f,\"sample_rate\":%d,\"bits\":%d,\"channels\":%d,\"frames\":%d,"
               "\"main_bytes\":%lld,\"corr_bytes\":%zu,\"pair_bytes\":%llu,"
               "\"base_match\":%s,\"base_md5_match\":%s,\"orig_match\":%s,\"orig_md5_match\":%s,"
               "\"is_zero_residual\":%s,\"max_abs_err\":%d,\"error_code\":%d,"
               "\"base_pcm_id\":",
               dur_s, base_y.sample_rate, base_y.bits, base_y.channels, base_y.frames,
               (long long)base_y.orig_bytes, corr_len, (unsigned long long)pair_bytes,
               vres.base_match ? "true" : "false", vres.base_md5_match ? "true" : "false",
               vres.orig_match ? "true" : "false", vres.orig_md5_match ? "true" : "false",
               vres.is_zero_residual ? "true" : "false", vres.max_abs_err, vres.error_code);
        fprint_json_str(stdout, vres.base_pcm_id_hex);
        printf(",\"orig_pcm_id\":"); fprint_json_str(stdout, vres.orig_pcm_id_hex);
        printf(",\"base_pcm_md5\":"); fprint_json_str(stdout, vres.base_pcm_md5_hex);
        printf(",\"orig_pcm_md5\":"); fprint_json_str(stdout, vres.orig_pcm_md5_hex);
        printf(",\"total_ms\":%.2f", tot_ms);
        if (!vres.ok) {
            printf(",\"error\":"); fprint_json_str(stdout, vres.error_msg);
        }
        printf("}\n");
    } else if (vres.ok) {
        if (!opt->quiet) {
            printf("FlatFLAC DualStream Verify: PASS (%.1f ms)\n", tot_ms);
            printf("  Main       : %s (%lld B)\n", main_path, (long long)base_y.orig_bytes);
            printf("  Correction : %s (%zu B, pair=%llu B, zero_residual=%s, max_abs_err=%d)\n",
                   corr_path, corr_len, (unsigned long long)pair_bytes,
                   vres.is_zero_residual ? "yes" : "no", vres.max_abs_err);
            printf("  Base MD5   : %s | SHA-256: %.16s...\n", vres.base_pcm_md5_hex, vres.base_pcm_id_hex);
            printf("  Orig MD5   : %s | SHA-256: %.16s...\n", vres.orig_pcm_md5_hex, vres.orig_pcm_id_hex);
        }
    } else {
        fprintf(stderr, "FlatFLAC DualStream Verify: FAIL (code=%d): %s\n", vres.error_code, vres.error_msg);
    }

    free(corr_buf);
    ff_audio_free(&base_y);
    free(corr_owned);
    return (rc_v == FFDS_OK && vres.ok) ? 0 : 3;
}

/* =========================================================================
 * DualStream Lossless Restorer (--restore <main.flac> [--correction] -o <out>)
 * ========================================================================= */
static int run_restore_mode(const CliOpts *opt) {
    double t0 = ff_now_sec();
    const char *main_path = opt->restore_main;
    const char *out_path = opt->output_path;
    if (!out_path || !out_path[0] || strcmp(out_path, "-") == 0) {
        fprintf(stderr, "flatflac --restore: requires -o <output.flac|output.wav> (stdout '-' not supported)\n");
        return 2;
    }

    char *corr_owned = NULL;
    const char *corr_path = opt->correction_path;
    if (!corr_path || !corr_path[0]) {
        corr_owned = ffds_default_corr_path(main_path);
        if (!corr_owned) return 4;
        corr_path = corr_owned;
    }

    if (ff_same_file(out_path, main_path) || ff_same_file(out_path, corr_path)) {
        fprintf(stderr, "flatflac --restore: output path must not overwrite main or correction input\n");
        free(corr_owned);
        return 2;
    }
    if (ff_file_exists(out_path)) {
        if (opt->skip_existing) {
            if (opt->json_out) {
                printf("{\"status\":\"skipped\",\"mode\":\"restore\",\"reason\":\"exists\",\"output\":");
                fprint_json_str(stdout, out_path); printf("}\n");
            } else if (!opt->quiet) {
                fprintf(stderr, "[SKIP] %s (output exists)\n", out_path);
            }
            free(corr_owned);
            return 0;
        }
        if (!opt->force) {
            if (opt->json_out) {
                printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":2,\"output\":");
                fprint_json_str(stdout, out_path);
                printf(",\"error\":\"output exists (use -f/--force or --skip-existing)\"}\n");
            } else {
                fprintf(stderr, "flatflac --restore: output already exists: %s (use -f/--force or --skip-existing)\n", out_path);
            }
            free(corr_owned);
            return 2;
        }
    }

    char err[512] = {0};
    AudioInput base_y = {0};
    int rc_rd = ff_read_audio(main_path, &base_y, err, sizeof(err));
    if (rc_rd != 0 || !base_y.is_flac_source) {
        if (rc_rd == 0) { snprintf(err, sizeof(err), "Main file is not a valid FLAC stream: %s", main_path); rc_rd = 2; }
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":%d,\"main\":", rc_rd);
            fprint_json_str(stdout, main_path);
            printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --restore: %s\n", err);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return rc_rd;
    }

    uint8_t *corr_buf = NULL;
    size_t corr_len = 0;
    if (ff_read_whole_file(corr_path, &corr_buf, &corr_len) != 0 || !corr_buf) {
        snprintf(err, sizeof(err), "Cannot read correction file: %s", corr_path);
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":4,\"main\":");
            fprint_json_str(stdout, main_path);
            printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --restore: %s\n", err);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return 4;
    }

    int32_t *recon_pcm = NULL;
    FfdsVerifyResult vres = {0};
    int rc_v = ffds_decode_and_verify(&base_y, corr_buf, corr_len, &recon_pcm, &vres);
    free(corr_buf);
    if (rc_v != FFDS_OK || !vres.ok || !recon_pcm) {
        free(recon_pcm);
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":3,\"error_code\":%d,\"main\":", vres.error_code);
            fprint_json_str(stdout, main_path);
            printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
            printf(",\"error\":"); fprint_json_str(stdout, vres.error_msg); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --restore: verification FAILED (code=%d): %s\n", vres.error_code, vres.error_msg);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return 3;
    }

    AudioInput recon_a = {0};
    recon_a.pcm = recon_pcm;
    recon_a.frames = base_y.frames;
    recon_a.sample_rate = base_y.sample_rate;
    recon_a.bits = base_y.bits;
    recon_a.channels = base_y.channels;

    int is_wav = ffds_is_wav_ext(out_path);
    uint8_t *out_buf = NULL;
    size_t out_len = 0;
    int rc_enc = 0;

    if (is_wav) {
        rc_enc = ffds_encode_wav(&recon_a, &out_buf, &out_len, err, sizeof(err));
        if (rc_enc == 0) {
            /* Check the actual serialized PCM, excluding optional RIFF padding. */
            uint8_t chk_md5[16];
            size_t bytes = (size_t)recon_a.frames * recon_a.channels * (recon_a.bits / 8);
            if (out_len != 44 + bytes + (bytes & 1)) {
                snprintf(err, sizeof(err), "Restored WAV length mismatch");
                rc_enc = 3;
            } else {
                ff_md5_bytes(out_buf + 44, bytes, chk_md5);
            }
            if (!rc_enc && memcmp(chk_md5, vres.orig_pcm_md5, 16) != 0) {
                snprintf(err, sizeof(err), "Restored WAV MD5 self-check failed");
                rc_enc = 3;
            }
        }
    } else {
        uint8_t *raw_flac = NULL, *st_buf = NULL;
        size_t raw_len = 0, st_len = 0;
        rc_enc = ff_lossless_pcm_with_seek(&recon_a, &raw_flac, &raw_len, &st_buf, &st_len);
        if (rc_enc != 0 || !raw_flac) {
            snprintf(err, sizeof(err), "Failed to encode restored lossless FLAC (rc=%d)", rc_enc);
            rc_enc = 3;
        } else {
            char enc_tag[128] = {0};
            if (opt->write_encoder_tag) {
                snprintf(enc_tag, sizeof(enc_tag), "FlatFLAC %s (restored-lossless)", FLATFLAC_VERSION);
            }
            out_buf = ff_inject_metadata(raw_flac, raw_len, &base_y.meta,
                                         opt->copy_metadata, opt->write_encoder_tag ? enc_tag : NULL,
                                         st_buf, st_len, &out_len);
            free(st_buf);
            if (!out_buf) { out_buf = raw_flac; out_len = raw_len; }
            else free(raw_flac);

            /* Independent libFLAC CRC/MD5 decode + exact PCM & STREAMINFO MD5 check before commit */
            DecodeAudit rau = {0};
            int rc_chk = ff_verify_and_score_flac(out_buf, out_len, recon_pcm, recon_a.frames,
                                                  recon_a.channels, recon_a.bits, opt->workers, &rau);
            int si_md5_ok = (out_len >= 42 && memcmp(out_buf + 26, vres.orig_pcm_md5, 16) == 0);
            if (rc_chk != 0 || !rau.ok || !rau.md5_ok || !rau.exact || !si_md5_ok) {
                snprintf(err, sizeof(err), "Restored lossless FLAC round-trip verification failed (rc=%d md5=%d exact=%d si_md5=%d)",
                         rc_chk, rau.md5_ok, rau.exact, si_md5_ok);
                rc_enc = 3;
            }
        }
    }

    if (rc_enc != 0) {
        free(out_buf);
        free(recon_pcm);
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":%d,\"output\":", rc_enc);
            fprint_json_str(stdout, out_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --restore: %s\n", err);
        }
        ff_audio_free(&base_y);
        free(corr_owned);
        return rc_enc;
    }

    int rc_wr = 0;
    if (ff_ensure_parent_dir(out_path) != 0) {
        snprintf(err, sizeof(err), "Cannot create parent directory for %s", out_path);
        rc_wr = 4;
    } else {
        rc_wr = ff_write_file_atomic(out_path, out_buf, out_len, opt->force, err, sizeof(err));
    }

    double tot_s = ff_now_sec() - t0;
    double dur_s = (base_y.sample_rate > 0) ? ((double)base_y.frames / (double)base_y.sample_rate) : 0.0;
    double rt = (tot_s > 0.0) ? (dur_s / tot_s) : 0.0;

    if (rc_wr != 0) {
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"mode\":\"restore\",\"code\":4,\"output\":");
            fprint_json_str(stdout, out_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
        } else {
            fprintf(stderr, "flatflac --restore: failed to write %s: %s\n", out_path, err);
        }
    } else if (opt->json_out) {
        printf("{\"status\":\"ok\",\"mode\":\"restore\",\"format\":\"%s\",\"main\":", is_wav ? "wav" : "flac");
        fprint_json_str(stdout, main_path);
        printf(",\"correction\":"); fprint_json_str(stdout, corr_path);
        printf(",\"output\":"); fprint_json_str(stdout, out_path);
        printf(",\"duration_s\":%.3f,\"sample_rate\":%d,\"bits\":%d,\"channels\":%d,\"frames\":%d,"
               "\"out_bytes\":%zu,\"corr_bytes\":%zu,\"restored_verified\":true,\"is_lossless\":true,"
               "\"base_pcm_id\":",
               dur_s, recon_a.sample_rate, recon_a.bits, recon_a.channels, recon_a.frames,
               out_len, corr_len);
        fprint_json_str(stdout, vres.base_pcm_id_hex);
        printf(",\"orig_pcm_id\":"); fprint_json_str(stdout, vres.orig_pcm_id_hex);
        printf(",\"base_pcm_md5\":"); fprint_json_str(stdout, vres.base_pcm_md5_hex);
        printf(",\"orig_pcm_md5\":"); fprint_json_str(stdout, vres.orig_pcm_md5_hex);
        printf(",\"total_s\":%.3f,\"restore_rt\":%.2f}\n", tot_s, rt);
    } else if (!opt->quiet) {
        fprintf(stderr, "[RESTORE OK] %s + %s -> %s (%s, %.2f MiB, MD5=%s, %.2fs / %.1fx RT)\n",
                main_path, corr_path, out_path, is_wav ? "WAV" : "FLAC",
                (double)out_len / 1048576.0, vres.orig_pcm_md5_hex, tot_s, rt);
    }

    free(out_buf);
    free(recon_pcm);
    ff_audio_free(&base_y);
    free(corr_owned);
    return rc_wr;
}

/* =========================================================================
 * Single File Processing Pipeline
 * ========================================================================= */
#ifdef _WIN32
static CRITICAL_SECTION g_out_cs;
static int g_out_cs_init = 0;
static void out_lock(void) { if (!g_out_cs_init) { InitializeCriticalSection(&g_out_cs); g_out_cs_init = 1; } EnterCriticalSection(&g_out_cs); }
static void out_unlock(void) { LeaveCriticalSection(&g_out_cs); }
#else
static pthread_mutex_t g_out_mtx = PTHREAD_MUTEX_INITIALIZER;
static void out_lock(void) { pthread_mutex_lock(&g_out_mtx); }
static void out_unlock(void) { pthread_mutex_unlock(&g_out_mtx); }
#endif

static int process_one_file(const CliOpts *opt, const char *in_path, const char *out_path, int per_file_workers) {
    double t_all0 = ff_now_sec();
    int is_stdout = (out_path && strcmp(out_path, "-") == 0);
    int is_stdin  = (strcmp(in_path, "-") == 0);
    char err[512] = {0};

    char *corr_path = NULL;
    if (opt->dualstream) {
        if (is_stdout || opt->in_place) {
            out_lock();
            fprintf(stderr, "flatflac: --dualstream is incompatible with --in-place or stdout '-'\n");
            out_unlock();
            return 2;
        }
        if (opt->correction_path && opt->correction_path[0]) {
            size_t cl = strlen(opt->correction_path) + 1;
            corr_path = (char *)malloc(cl);
            if (corr_path) memcpy(corr_path, opt->correction_path, cl);
        } else {
            corr_path = ffds_default_corr_path(out_path);
        }
        if (!corr_path) return 4;
        if (!opt->dry_run && ff_same_file(out_path, corr_path)) {
            out_lock();
            fprintf(stderr, "flatflac: main and correction paths resolve to the same file\n");
            out_unlock();
            free(corr_path);
            return 2;
        }
        if (!is_stdin && !opt->dry_run && ff_same_file(in_path, corr_path)) {
            out_lock();
            fprintf(stderr, "flatflac: refusing to overwrite input file with correction sidecar: %s\n", corr_path);
            out_unlock();
            free(corr_path);
            return 2;
        }
    }

    int target_exists = (!is_stdout && !opt->in_place && !opt->dry_run) &&
                        (ff_file_exists(out_path) || (corr_path && ff_file_exists(corr_path)));
    if (target_exists) {
        if (opt->skip_existing) {
            out_lock();
            if (opt->json_out) {
                printf("{\"status\":\"skipped\",\"reason\":\"exists\",\"input\":");
                fprint_json_str(stdout, in_path);
                printf(",\"output\":"); fprint_json_str(stdout, out_path);
                if (corr_path) { printf(",\"correction\":"); fprint_json_str(stdout, corr_path); }
                printf("}\n");
                fflush(stdout);
            } else if (!opt->quiet) {
                fprintf(stderr, "[SKIP] %s (%s exists)\n", in_path, opt->dualstream ? "output pair target" : "output");
            }
            out_unlock();
            free(corr_path);
            return 0;
        }
        if (opt->dualstream || !opt->force) {
            const char *message = opt->dualstream
                ? "DualStream target exists (choose new names or --skip-existing)"
                : "output exists (use -f/--force or --skip-existing)";
            out_lock();
            if (opt->json_out) {
                printf("{\"status\":\"error\",\"code\":2,\"input\":");
                fprint_json_str(stdout, in_path);
                printf(",\"error\":");
                fprint_json_str(stdout, message);
                printf("}\n");
                fflush(stdout);
            } else {
                fprintf(stderr, "flatflac: %s: %s\n", message, out_path);
            }
            out_unlock();
            free(corr_path);
            return 2;
        }
    }
    if (!is_stdin && !is_stdout && !opt->in_place && !opt->dry_run && ff_same_file(in_path, out_path)) {
        out_lock();
        fprintf(stderr, "flatflac: refusing to overwrite input file without --in-place: %s\n", in_path);
        out_unlock();
        free(corr_path);
        return 2;
    }

    AudioInput ain = {0};
    int rc_rd = ff_read_audio(in_path, &ain, err, sizeof(err));
    if (rc_rd != 0) {
        out_lock();
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"code\":%d,\"input\":", rc_rd);
            fprint_json_str(stdout, in_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
            fflush(stdout);
        } else {
            fprintf(stderr, "flatflac: %s: %s\n", in_path, err);
        }
        out_unlock();
        free(corr_path);
        return rc_rd;
    }

    /* Anti-recompression guard */
    char guard_msg[256] = {0};
    if (!opt->force && ff_detect_recompression(&ain, guard_msg, sizeof(guard_msg))) {
        out_lock();
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"code\":2,\"input\":");
            fprint_json_str(stdout, in_path);
            printf(",\"error\":"); fprint_json_str(stdout, guard_msg); printf("}\n");
            fflush(stdout);
        } else {
            fprintf(stderr, "flatflac: %s: %s (pass --force to override)\n", in_path, guard_msg);
        }
        out_unlock();
        ff_audio_free(&ain);
        free(corr_path);
        return 2;
    }

    double dur_s = (double)ain.frames / (double)ain.sample_rate;
    if (opt->dry_run) {
        out_lock();
        if (opt->json_out) {
            printf("{\"status\":\"dry_run\",\"input\":");
            fprint_json_str(stdout, in_path);
            printf(",\"output\":"); fprint_json_str(stdout, out_path);
            if (corr_path) { printf(",\"dualstream\":true,\"correction\":"); fprint_json_str(stdout, corr_path); }
            printf(",\"duration_s\":%.3f,\"sample_rate\":%d,\"bits\":%d,\"channels\":%d,\"orig_bytes\":%lld}\n",
                   dur_s, ain.sample_rate, ain.bits, ain.channels, (long long)ain.orig_bytes);
            fflush(stdout);
        } else if (!opt->quiet) {
            if (corr_path) {
                fprintf(stderr, "[DRY-RUN] %s -> %s + %s (%dch %db/%dHz, %.2fs)\n",
                        in_path, out_path, corr_path, ain.channels, ain.bits, ain.sample_rate, dur_s);
            } else {
                fprintf(stderr, "[DRY-RUN] %s -> %s (%dch %db/%dHz, %.2fs)\n",
                        in_path, out_path, ain.channels, ain.bits, ain.sample_rate, dur_s);
            }
        }
        out_unlock();
        ff_audio_free(&ain);
        free(corr_path);
        return 0;
    }

    /* Build engine options */
    FfEncodeOpts eopts = {0};
    eopts.mode = opt->mode;
    eopts.target_snr_db = opt->target_snr_db;
    eopts.budget_bytes = (opt->mode == 0) ? (int64_t)llround(opt->target_bitrate_kbps * 1000.0 * dur_s / 8.0) : 0;
    eopts.max_bytes = (opt->max_bitrate_kbps > 0.0) ? (int64_t)llround(opt->max_bitrate_kbps * 1000.0 * dur_s / 8.0) : 0;
    eopts.backend = opt->backend;
    eopts.device_index = opt->device_index;
    eopts.workers = per_file_workers;
    eopts.use_joint = opt->use_joint;
    eopts.use_lpc_cd = opt->use_lpc_cd;
    eopts.equal_screen = opt->equal_screen;
    eopts.compat_fixed = opt->compat_fixed;

    FfEncodeResult eres = {0};
    int rc_enc = ff_encode_trackA(ain.pcm, ain.frames, ain.sample_rate, ain.channels, ain.bits,
                                  &eopts, &eres, err, sizeof(err));
    const int limited = opt->mode == 0 || opt->max_bitrate_kbps > 0.0;
    const int64_t budget = opt->mode == 0 ? eopts.budget_bytes : eopts.max_bytes;
    size_t core_bytes = eres.flac_len;
    /* Authoritative check after reframing, including mono and very short files. */
    if (!rc_enc && limited && (int64_t)core_bytes > budget) {
        snprintf(err, sizeof(err), "No feasible encode within core budget (%lld bytes, candidate %zu). Increase bitrate.",
                 (long long)budget, core_bytes);
        ff_encode_result_free(&eres);
        rc_enc = 3;
    }
    if (rc_enc != 0) {
        out_lock();
        if (opt->json_out) {
            printf("{\"status\":\"error\",\"code\":%d,\"input\":", rc_enc);
            fprint_json_str(stdout, in_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
            fflush(stdout);
        } else {
            fprintf(stderr, "flatflac: encode failed for %s: %s\n", in_path, err);
        }
        out_unlock();
        ff_audio_free(&ain);
        free(corr_path);
        return rc_enc;
    }

    /* Build SEEKTABLE & inject preserved metadata + ENCODER tag */
    size_t st_len = 0;
    uint8_t *st_buf = ff_build_seektable(eres.frame_lens, eres.frame_samples, eres.n_frames, ain.sample_rate, &st_len);

    char enc_tag[128] = {0};
    if (opt->write_encoder_tag) {
        snprintf(enc_tag, sizeof(enc_tag), opt->compat_fixed ? "FlatFLAC %s (%s,compat-2048)" : "FlatFLAC %s (%s)",
                 FLATFLAC_VERSION, opt->mode_label);
    }

    size_t final_len = 0;
    uint8_t *final_buf = ff_inject_metadata(
        eres.flac_buf, eres.flac_len, &ain.meta,
        opt->copy_metadata, opt->write_encoder_tag ? enc_tag : NULL,
        st_buf, st_len, &final_len
    );
    free(st_buf);
    if (!final_buf) {
        final_buf = eres.flac_buf;
        final_len = eres.flac_len;
        eres.flac_buf = NULL;
    }

    /* --keep-smaller lossless byte-exact fallback when source was FLAC */
    int kept_original = 0;
    if (opt->keep_smaller && ain.is_flac_source && ain.orig_bytes > 0 && (int64_t)final_len >= ain.orig_bytes) {
        uint8_t *orig_raw = NULL;
        size_t orig_raw_len = 0;
        if (ain.raw_flac_stdin && ain.raw_flac_stdin_len > 0) {
            orig_raw = (uint8_t *)malloc(ain.raw_flac_stdin_len);
            if (orig_raw) { memcpy(orig_raw, ain.raw_flac_stdin, ain.raw_flac_stdin_len); orig_raw_len = ain.raw_flac_stdin_len; }
        } else if (!is_stdin) {
            ff_read_whole_file(in_path, &orig_raw, &orig_raw_len);
        }
        /* A kept source has its own metadata. Count only its real frame area. */
        size_t orig_core = orig_raw_len;
        if (orig_raw && orig_raw_len >= 42 && !memcmp(orig_raw, "fLaC", 4)) {
            size_t off = 4;
            while (off <= orig_raw_len - 4) {
                unsigned last = orig_raw[off] & 128;
                size_t len = ((size_t)orig_raw[off+1] << 16) | ((size_t)orig_raw[off+2] << 8) | orig_raw[off+3];
                off += 4;
                if (len > orig_raw_len - off) break;
                off += len;
                if (last) { orig_core = orig_raw_len - off + 42; break; }
            }
        }
        if (orig_raw && orig_raw_len > 0 && (!limited || (int64_t)orig_core <= budget)) {
            core_bytes = orig_core;
            free(final_buf);
            final_buf = orig_raw;
            final_len = orig_raw_len;
            kept_original = 1;
        } else free(orig_raw);
    }

    /* Optional in-process libFLAC CRC/MD5 decode + multi-threaded AVX2+FMA3 audit (--verify) */
    DecodeAudit au = {0};
    int verify_ran = 0;
    double verify_ms = 0.0;
    if (opt->verify || opt->dualstream) {
        double tv0 = ff_now_sec();
        int rc_v = ff_verify_and_score_flac(final_buf, final_len, ain.pcm, ain.frames, ain.channels, ain.bits, per_file_workers, &au);
        verify_ms = (ff_now_sec() - tv0) * 1000.0;
        verify_ran = 1;
        if (rc_v != 0 || !au.ok || !au.md5_ok || au.new_clips > 0 || au.t_viol_samples > 0) {
            out_lock();
            if (opt->json_out) {
                printf("{\"status\":\"error\",\"code\":3,\"input\":");
                fprint_json_str(stdout, in_path);
                printf(",\"error\":\"verification failed (rc=%d md5=%d clips=%d t_viol=%d)\"}\n",
                       rc_v, au.md5_ok, au.new_clips, au.t_viol_samples);
                fflush(stdout);
            } else {
                fprintf(stderr, "flatflac: verification FAILED for %s (rc=%d md5=%d clips=%d t_viol=%d)\n",
                        in_path, rc_v, au.md5_ok, au.new_clips, au.t_viol_samples);
            }
            out_unlock();
            free(final_buf);
            ff_encode_result_free(&eres);
            ff_audio_free(&ain);
            free(corr_path);
            return 3;
        }
    }

    /* Optional DualStream sidecar generation & mandatory self-verification (leaves final_buf byte-identical!) */
    uint8_t *corr_buf = NULL;
    size_t corr_len = 0;
    FfdsVerifyResult ds_res = {0};
    if (opt->dualstream) {
        AudioInput base_y = {0};
        int rc_db = decode_flac_mem(final_buf, final_len, &base_y, err, sizeof(err));
        if (rc_db != 0) {
            out_lock();
            if (opt->json_out) {
                printf("{\"status\":\"error\",\"code\":3,\"input\":");
                fprint_json_str(stdout, in_path);
                printf(",\"error\":\"DualStream base FLAC decode failed: %s\"}\n", err);
                fflush(stdout);
            } else {
                fprintf(stderr, "flatflac: DualStream base FLAC decode failed for %s: %s\n", in_path, err);
            }
            out_unlock();
            ff_audio_free(&base_y);
            free(final_buf);
            ff_encode_result_free(&eres);
            ff_audio_free(&ain);
            free(corr_path);
            return 3;
        }
        int rc_ds = ffds_encode(&ain, &base_y, &corr_buf, &corr_len, &ds_res);
        ff_audio_free(&base_y);
        if (rc_ds != FFDS_OK || !ds_res.ok || !corr_buf) {
            out_lock();
            if (opt->json_out) {
                printf("{\"status\":\"error\",\"code\":3,\"input\":");
                fprint_json_str(stdout, in_path);
                printf(",\"error\":"); fprint_json_str(stdout, ds_res.error_msg[0] ? ds_res.error_msg : "DualStream encode/self-verify failed");
                printf("}\n");
                fflush(stdout);
            } else {
                fprintf(stderr, "flatflac: DualStream encode/verify FAILED for %s (code=%d): %s\n",
                        in_path, rc_ds, ds_res.error_msg);
            }
            out_unlock();
            free(corr_buf);
            free(final_buf);
            ff_encode_result_free(&eres);
            ff_audio_free(&ain);
            free(corr_path);
            return 3;
        }
    }

    /* Atomic write or stdout stream (or safe pair commit for DualStream) */
    int rc_wr = 0;
    if (opt->dualstream) {
        if (ff_ensure_parent_dir(corr_path) != 0 || ff_ensure_parent_dir(out_path) != 0) {
            snprintf(err, sizeof(err), "cannot create parent directory");
            rc_wr = 4;
        } else {
            rc_wr = ffds_write_pair_safe(out_path, final_buf, final_len,
                                         corr_path, corr_buf, corr_len,
                                         err, sizeof(err));
        }
    } else if (is_stdout) {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        if (fwrite(final_buf, 1, final_len, stdout) != final_len || fflush(stdout) != 0) {
            snprintf(err, sizeof(err), "stdout write failed");
            rc_wr = 4;
        }
    } else {
        if (ff_ensure_parent_dir(out_path) != 0) {
            snprintf(err, sizeof(err), "cannot create parent directory");
            rc_wr = 4;
        } else {
            rc_wr = ff_write_file_atomic(out_path, final_buf, final_len, (opt->force || opt->in_place), err, sizeof(err));
        }
    }
    if (rc_wr != 0) {
        out_lock();
        if (opt->json_out && !is_stdout) {
            printf("{\"status\":\"error\",\"code\":%d,\"input\":", rc_wr);
            fprint_json_str(stdout, in_path);
            printf(",\"error\":"); fprint_json_str(stdout, err); printf("}\n");
            fflush(stdout);
        } else {
            fprintf(stderr, "flatflac: failed to write %s: %s\n", out_path, err);
        }
        out_unlock();
        free(corr_buf);
        free(final_buf);
        ff_encode_result_free(&eres);
        ff_audio_free(&ain);
        free(corr_path);
        return (rc_wr == 2) ? 2 : 4;
    }

    double tot_s = ff_now_sec() - t_all0;
    double out_kbps = (dur_s > 0.0) ? ((double)final_len * 8.0 / 1000.0 / dur_s) : 0.0;
    double orig_kbps = (ain.orig_bytes > 0 && dur_s > 0.0) ? ((double)ain.orig_bytes * 8.0 / 1000.0 / dur_s) : 0.0;
    double sav_pct = (ain.orig_bytes > 0) ? (100.0 * (1.0 - (double)final_len / (double)ain.orig_bytes)) : 0.0;
    double rt = (tot_s > 0.0) ? (dur_s / tot_s) : 0.0;
    double enc_rt = (eres.seconds > 0.0) ? (dur_s / eres.seconds) : 0.0;

    out_lock();
    if (opt->json_out && !is_stdout) {
        printf("{\"status\":\"ok\",\"input\":");
        fprint_json_str(stdout, in_path);
        printf(",\"output\":");
        fprint_json_str(stdout, out_path);
        printf(",\"mode\":");
        fprint_json_str(stdout, opt->mode_label);
        printf(",\"backend\":");
        fprint_json_str(stdout, kept_original ? "kept-original" : eres.backend_used);
        printf(",\"duration_s\":%.3f,\"sample_rate\":%d,\"bits\":%d,\"channels\":%d,"
               "\"orig_bytes\":%lld,\"out_bytes\":%zu,\"orig_kbps\":%.2f,\"out_kbps\":%.2f,\"savings_pct\":%.2f,"
               "\"is_lossless\":%s,\"kept_original\":%s,\"capped_max_bitrate\":%s,\"compat_fixed\":%s,"
               "\"encode_s\":%.3f,\"total_s\":%.3f,\"encode_rt\":%.2f,\"total_rt\":%.2f,"
               "\"gpu_s\":%.3f,\"cd_s\":%.3f,\"cd_used\":%d",
               dur_s, ain.sample_rate, ain.bits, ain.channels,
               (long long)ain.orig_bytes, final_len, orig_kbps, out_kbps, sav_pct,
               (eres.is_lossless || kept_original) ? "true" : "false",
               kept_original ? "true" : "false",
               eres.capped_by_max_bitrate ? "true" : "false",
               opt->compat_fixed ? "true" : "false",
               eres.seconds, tot_s, enc_rt, rt, eres.gpu_s, eres.cd_s, eres.cd_used);
        printf(",\"core_bytes\":%zu,\"budget_bytes\":%lld,\"equal_screen\":%s",
               core_bytes, (long long)budget, opt->equal_screen ? "true" : "false");
        printf(",\"repair_excess_bytes\":%lld", kept_original ? 0LL : (long long)eres.repair_excess_bytes);
        printf(",\"workers\":%d", per_file_workers);
        if (verify_ran) {
            printf(",\"verified\":true,\"md5_ok\":true,\"snr_db\":%.4f,\"seg_snr_db\":%.4f,"
                   "\"p01_db\":%.4f,\"p10_db\":%.4f,\"worst512_db\":%.4f,\"weighted_d\":%.8e,"
                   "\"new_clips\":%d,\"t_viol_samples\":%d,\"verify_ms\":%.2f,\"audit_ms\":%.2f",
                   au.snr_db, au.seg_snr_db, au.p01_db, au.p10_db, au.worst512_db, au.weighted_d,
                   au.new_clips, au.t_viol_samples, verify_ms, au.audit_ms);
        }
        if (opt->dualstream) {
            printf(",\"dualstream\":true,\"correction\":");
            fprint_json_str(stdout, corr_path);
            printf(",\"corr_bytes\":%zu,\"pair_bytes\":%zu,\"pair_verified\":true,"
                   "\"is_zero_residual\":%s,\"max_abs_err\":%d,\"base_pcm_id\":",
                   corr_len, final_len + corr_len,
                   ds_res.is_zero_residual ? "true" : "false", ds_res.max_abs_err);
            fprint_json_str(stdout, ds_res.base_pcm_id_hex);
            printf(",\"orig_pcm_id\":"); fprint_json_str(stdout, ds_res.orig_pcm_id_hex);
            printf(",\"base_pcm_md5\":"); fprint_json_str(stdout, ds_res.base_pcm_md5_hex);
            printf(",\"orig_pcm_md5\":"); fprint_json_str(stdout, ds_res.orig_pcm_md5_hex);
        }
        printf("}\n");
        fflush(stdout);
    } else if (!opt->quiet) {
        fprintf(stderr, "[OK] %s -> %s | %.2f -> %.2f MiB | %.1f kbps (%+.1f%%) | %s | %.2fs (%.1fx RT, enc %.1fx)",
                in_path, out_path, (double)ain.orig_bytes / 1048576.0, (double)final_len / 1048576.0,
                out_kbps, -sav_pct,
                kept_original ? "kept-original" : eres.backend_used, tot_s, rt, enc_rt);
        if (eres.capped_by_max_bitrate) fprintf(stderr, " [capped]");
        if (!kept_original && eres.repair_excess_bytes > 0)
            fprintf(stderr, " | core budget: %lld B over before repair, %lld B left",
                    (long long)eres.repair_excess_bytes, (long long)(budget - (int64_t)core_bytes));
        if (verify_ran) {
            fprintf(stderr, " | VERIFY PASS SNR=%.2f dB P01=%.2f dB clips=0 Tviol=0 (%.0fms, avx2=%.1fms)",
                    au.snr_db, au.p01_db, verify_ms, au.audit_ms);
        }
        if (opt->dualstream) {
            fprintf(stderr, " | DS +%.2f MiB (.flatflacc, pair %.2f MiB, MD5+SHA256 OK)",
                    (double)corr_len / 1048576.0, (double)(final_len + corr_len) / 1048576.0);
        }
        fprintf(stderr, "\n");
    }
    out_unlock();

    free(corr_buf);
    free(final_buf);
    ff_encode_result_free(&eres);
    ff_audio_free(&ain);
    free(corr_path);
    return 0;
}

/* =========================================================================
 * Batch Concurrent Runner (-j N)
 * ========================================================================= */
typedef struct {
    const CliOpts *opt;
    const StrVec *files;
    int per_file_workers;
    volatile long next_idx;
    volatile long ok_cnt;
    volatile long fail_cnt;
} BatchState;

static void batch_run_loop(BatchState *bs) {
    for (;;) {
        if (ff_is_aborted()) break;
#ifdef _WIN32
        long idx = InterlockedIncrement(&bs->next_idx) - 1;
#else
        long idx = __atomic_fetch_add(&bs->next_idx, 1, __ATOMIC_RELAXED);
#endif
        if (idx >= bs->files->count) break;
        const char *in_f = bs->files->items[idx];
        char *out_f = map_batch_output_path(in_f, bs->opt->input_path, bs->opt->output_path, bs->opt->in_place);
        int rc = process_one_file(bs->opt, in_f, out_f, bs->per_file_workers);
        free(out_f);
#ifdef _WIN32
        if (rc == 0) InterlockedIncrement(&bs->ok_cnt);
        else InterlockedIncrement(&bs->fail_cnt);
#else
        if (rc == 0) __atomic_fetch_add(&bs->ok_cnt, 1, __ATOMIC_RELAXED);
        else __atomic_fetch_add(&bs->fail_cnt, 1, __ATOMIC_RELAXED);
#endif
    }
}

#ifdef _WIN32
static DWORD WINAPI batch_worker_th(LPVOID arg) { batch_run_loop((BatchState *)arg); return 0; }
#else
static void *batch_worker_th(void *arg) { batch_run_loop((BatchState *)arg); return NULL; }
#endif

/* =========================================================================
 * Main Entrypoint (UTF-8 argv on both Linux and Windows via wmain wrapper)
 * ========================================================================= */
static int flatflac_main(int argc, char **argv) {
    ff_install_signal_handlers();

    CliOpts opt;
    memset(&opt, 0, sizeof(opt));
    opt.mode = 2;
    opt.target_snr_db = 55.0;
    snprintf(opt.mode_label, sizeof(opt.mode_label), "auto:balanced");
    opt.backend = FF_BACKEND_AUTO;
    opt.device_index = 0;
    int ncpu = get_cpu_count();
    opt.workers = (ncpu > 8) ? 8 : ncpu;
    opt.jobs = 1;
    opt.copy_metadata = 1;
    opt.write_encoder_tag = 1;
    opt.use_joint = 1;
    opt.use_lpc_cd = 1;

    if (argc <= 1) {
        print_help(stderr);
        return 2;
    }

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_help(stdout);
            return 0;
        } else if (strcmp(a, "--version") == 0) {
            printf("FlatFLAC %s (C11 Native: AVX2+FMA3 / Vulkan 1.1 / OpenCL 1.2)\n", FLATFLAC_VERSION);
            return 0;
        } else if (strcmp(a, "--list-devices") == 0) {
            char jbuf[4096];
            ff_list_devices_json(jbuf, sizeof(jbuf));
            printf("%s\n", jbuf);
            return 0;
        } else if (strcmp(a, "-o") == 0 || strcmp(a, "--output") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing argument for %s\n", a); return 2; }
            opt.output_path = argv[i];
        } else if (strcmp(a, "--auto") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing preset for --auto\n"); return 2; }
            if (opt.mode_set) { fprintf(stderr, "flatflac: --auto/--snr/--bitrate are mutually exclusive\n"); return 2; }
            opt.mode = 2; opt.mode_set = 1;
            if (strcmp(argv[i], "compact") == 0) { opt.target_snr_db = 50.0; snprintf(opt.mode_label, sizeof(opt.mode_label), "auto:compact"); }
            else if (strcmp(argv[i], "balanced") == 0) { opt.target_snr_db = 55.0; snprintf(opt.mode_label, sizeof(opt.mode_label), "auto:balanced"); }
            else if (strcmp(argv[i], "quality") == 0) { opt.target_snr_db = 60.0; snprintf(opt.mode_label, sizeof(opt.mode_label), "auto:quality"); }
            else { fprintf(stderr, "flatflac: unknown --auto preset '%s' (expected compact|balanced|quality)\n", argv[i]); return 2; }
        } else if (strcmp(a, "--snr") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing value for --snr\n"); return 2; }
            if (opt.mode_set) { fprintf(stderr, "flatflac: --auto/--snr/--bitrate are mutually exclusive\n"); return 2; }
            opt.mode = 2; opt.mode_set = 1;
            opt.target_snr_db = atof(argv[i]);
            if (!isfinite(opt.target_snr_db) || opt.target_snr_db <= 10.0 || opt.target_snr_db > 130.0) { fprintf(stderr, "flatflac: invalid --snr %.2f\n", opt.target_snr_db); return 2; }
            snprintf(opt.mode_label, sizeof(opt.mode_label), "snr:%.2fdB", opt.target_snr_db);
        } else if (strcmp(a, "--bitrate") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing value for --bitrate\n"); return 2; }
            if (opt.mode_set) { fprintf(stderr, "flatflac: --auto/--snr/--bitrate are mutually exclusive\n"); return 2; }
            opt.mode = 0; opt.mode_set = 1;
            opt.target_bitrate_kbps = atof(argv[i]);
            if (!isfinite(opt.target_bitrate_kbps) || opt.target_bitrate_kbps <= 32.0 || opt.target_bitrate_kbps > 10000.0) { fprintf(stderr, "flatflac: invalid --bitrate %.2f\n", opt.target_bitrate_kbps); return 2; }
            snprintf(opt.mode_label, sizeof(opt.mode_label), "bitrate:%.0fk", opt.target_bitrate_kbps);
        } else if (strcmp(a, "--max-bitrate") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing value for --max-bitrate\n"); return 2; }
            opt.max_bitrate_kbps = atof(argv[i]);
            if (!isfinite(opt.max_bitrate_kbps) || opt.max_bitrate_kbps > 10000.0 || opt.max_bitrate_kbps <= 32.0) { fprintf(stderr, "flatflac: invalid --max-bitrate %.2f\n", opt.max_bitrate_kbps); return 2; }
        } else if (strcmp(a, "--backend") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing argument for --backend\n"); return 2; }
            if (strcmp(argv[i], "auto") == 0) opt.backend = FF_BACKEND_AUTO;
            else if (strcmp(argv[i], "cpu") == 0) opt.backend = FF_BACKEND_CPU;
            else if (strcmp(argv[i], "vulkan") == 0) opt.backend = FF_BACKEND_VULKAN;
            else if (strcmp(argv[i], "opencl") == 0) opt.backend = FF_BACKEND_OPENCL;
            else { fprintf(stderr, "flatflac: unknown --backend '%s' (expected auto|cpu|vulkan|opencl)\n", argv[i]); return 2; }
        } else if (strcmp(a, "--device") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing argument for --device\n"); return 2; }
            opt.device_index = atoi(argv[i]);
        } else if (strcmp(a, "-w") == 0 || strcmp(a, "--workers") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing argument for %s\n", a); return 2; }
            opt.workers = atoi(argv[i]);
            if (opt.workers < 1) opt.workers = 1;
            if (opt.workers > 32) opt.workers = 32;
        } else if (strcmp(a, "-j") == 0 || strcmp(a, "--jobs") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing argument for %s\n", a); return 2; }
            opt.jobs = atoi(argv[i]);
            if (opt.jobs < 1) opt.jobs = 1;
            if (opt.jobs > 32) opt.jobs = 32;
        } else if (strcmp(a, "--dualstream") == 0) {
            opt.dualstream = 1;
        } else if (strcmp(a, "--correction") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing path for --correction\n"); return 2; }
            opt.correction_path = argv[i];
        } else if (strcmp(a, "--verify-pair") == 0) {
            if (i + 1 < argc && argv[i + 1][0] != '-') opt.verify_pair_main = argv[++i];
            else opt.verify_pair_main = (char *)"";
        } else if (strcmp(a, "--restore") == 0) {
            if (i + 1 < argc && argv[i + 1][0] != '-') opt.restore_main = argv[++i];
            else opt.restore_main = (char *)"";
        } else if (strcmp(a, "--analyze") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing reference path for --analyze\n"); return 2; }
            opt.analyze_ref = argv[i];
        } else if (strcmp(a, "--libflac") == 0) {
            if (++i >= argc) { fprintf(stderr, "flatflac: missing path for --libflac\n"); return 2; }
            opt.libflac_path = argv[i];
        } else if (strcmp(a, "-r") == 0 || strcmp(a, "--recursive") == 0) {
            opt.recursive = 1;
        } else if (strcmp(a, "--in-place") == 0) {
            opt.in_place = 1;
        } else if (strcmp(a, "--skip-existing") == 0) {
            opt.skip_existing = 1;
        } else if (strcmp(a, "--keep-smaller") == 0) {
            opt.keep_smaller = 1;
        } else if (strcmp(a, "--verify") == 0) {
            opt.verify = 1;
        } else if (strcmp(a, "--dry-run") == 0) {
            opt.dry_run = 1;
        } else if (strcmp(a, "-f") == 0 || strcmp(a, "--force") == 0) {
            opt.force = 1;
        } else if (strcmp(a, "--no-metadata") == 0) {
            opt.copy_metadata = 0;
        } else if (strcmp(a, "--no-encoder-tag") == 0) {
            opt.write_encoder_tag = 0;
        } else if (strcmp(a, "--no-joint") == 0) {
            opt.use_joint = 0;
        } else if (strcmp(a, "--no-cd") == 0) {
            opt.use_lpc_cd = 0;
        } else if (strcmp(a, "--equal-screen") == 0) {
            opt.equal_screen = 1;
        } else if (strcmp(a, "--compat") == 0 || strcmp(a, "--fixed-blocksize") == 0) {
            opt.compat_fixed = 1;
        } else if (strcmp(a, "--json") == 0) {
            opt.json_out = 1;
        } else if (strcmp(a, "-q") == 0 || strcmp(a, "--quiet") == 0) {
            opt.quiet = 1;
        } else if (strcmp(a, "--no-progress") == 0) {
            opt.no_progress = 1;
        } else if (a[0] == '-' && a[1] != '\0') {
            fprintf(stderr, "flatflac: unknown option '%s' (run with --help)\n", a);
            return 2;
        } else {
            if (!opt.input_path) opt.input_path = argv[i];
            else if (!opt.output_path) opt.output_path = argv[i];
            else { fprintf(stderr, "flatflac: unexpected positional argument '%s'\n", a); return 2; }
        }
    }

    /* Resolve positional main file for --verify-pair / --restore if given before the flag */
    if (opt.verify_pair_main && !opt.verify_pair_main[0]) opt.verify_pair_main = opt.input_path;
    if (opt.restore_main && !opt.restore_main[0]) opt.restore_main = opt.input_path;

    int special_modes = (opt.analyze_ref != NULL) + (opt.verify_pair_main != NULL) + (opt.restore_main != NULL);
    if (special_modes > 1) {
        fprintf(stderr, "flatflac: --analyze, --verify-pair, and --restore are mutually exclusive\n");
        return 2;
    }
    if (opt.dualstream && (opt.verify_pair_main || opt.restore_main || opt.analyze_ref)) {
        fprintf(stderr, "flatflac: --dualstream is only valid when encoding\n");
        return 2;
    }
    if (opt.correction_path && !opt.dualstream && !opt.verify_pair_main && !opt.restore_main) {
        fprintf(stderr, "flatflac: --correction requires --dualstream, --verify-pair, or --restore\n");
        return 2;
    }
    if (opt.dualstream && opt.in_place) {
        fprintf(stderr, "flatflac: --dualstream cannot be combined with --in-place\n");
        return 2;
    }
    if (opt.dualstream && opt.output_path && strcmp(opt.output_path, "-") == 0) {
        fprintf(stderr, "flatflac: --dualstream cannot write to stdout '-'\n");
        return 2;
    }
    if (!opt.verify_pair_main && !opt.restore_main && !opt.input_path) {
        fprintf(stderr, "flatflac: missing input file or directory (run with --help)\n");
        return 2;
    }
    if ((opt.verify_pair_main && !opt.verify_pair_main[0]) || (opt.restore_main && !opt.restore_main[0])) {
        fprintf(stderr, "flatflac: missing main FLAC path for --verify-pair / --restore\n");
        return 2;
    }

    /* Load libFLAC once at startup */
    char default_lib[2048] = {0};
    const char *lib_p = opt.libflac_path;
    if (!lib_p || !lib_p[0]) {
        find_default_libflac(default_lib, sizeof(default_lib));
        lib_p = default_lib[0] ? default_lib : NULL;
    }
    ff_engine_global_init(lib_p);
    if (ff_io_init_libflac(lib_p) != 0) {
        fprintf(stderr, "flatflac: failed to load libFLAC shared library (install libflac12/libflac14 on Linux or place libFLAC.dll beside flatflac.exe)\n");
        return 4;
    }

    /* Standalone --verify-pair / --restore / --analyze modes */
    if (opt.verify_pair_main) {
        int rc = run_verify_pair_mode(&opt);
        ff_engine_global_shutdown();
        return rc;
    }
    if (opt.restore_main) {
        int rc = run_restore_mode(&opt);
        ff_engine_global_shutdown();
        return rc;
    }
    if (opt.analyze_ref) {
        int rc = run_analyze_mode(&opt);
        ff_engine_global_shutdown();
        return rc;
    }

    /* Directory batch mode vs Single file mode */
    int is_stdin = (strcmp(opt.input_path, "-") == 0);
    int is_dir = (!is_stdin && ff_is_directory(opt.input_path));
    if (is_dir) {
        if (opt.dualstream && opt.correction_path) {
            fprintf(stderr, "flatflac: --correction cannot be set to a single file path in directory batch mode\n");
            ff_engine_global_shutdown();
            return 2;
        }
        if (!opt.in_place && (!opt.output_path || strcmp(opt.output_path, "-") == 0)) {
            fprintf(stderr, "flatflac: directory input requires -o <out_dir> or --in-place\n");
            ff_engine_global_shutdown();
            return 2;
        }
        StrVec files = {0};
        collect_dir_files(opt.input_path, opt.recursive, &files);
        if (files.count == 0) {
            if (!opt.quiet) fprintf(stderr, "flatflac: no supported FLAC/WAV/AIFF files found in %s\n", opt.input_path);
            sv_free(&files);
            ff_engine_global_shutdown();
            return 0;
        }
        qsort(files.items, (size_t)files.count, sizeof(char *), cmp_str_ptr);

        int nj = (opt.jobs < files.count) ? opt.jobs : files.count;
        if (nj > opt.workers) nj = opt.workers;
        int pfw = opt.workers / nj;
        if (pfw < 1) pfw = 1;
        BatchState bs = { &opt, &files, pfw, 0, 0, 0 };

        if (nj <= 1) {
            batch_run_loop(&bs);
        } else {
#ifdef _WIN32
            HANDLE ths[32];
            for (int t = 0; t < nj - 1; t++) ths[t] = CreateThread(NULL, 0, batch_worker_th, &bs, 0, NULL);
            batch_run_loop(&bs);
            WaitForMultipleObjects((DWORD)(nj - 1), ths, TRUE, INFINITE);
            for (int t = 0; t < nj - 1; t++) CloseHandle(ths[t]);
#else
            pthread_t ths[32];
            for (int t = 0; t < nj - 1; t++) pthread_create(&ths[t], NULL, batch_worker_th, &bs);
            batch_run_loop(&bs);
            for (int t = 0; t < nj - 1; t++) pthread_join(ths[t], NULL);
#endif
        }

        int final_rc = (bs.fail_cnt == 0) ? 0 : ((bs.ok_cnt > 0) ? 5 : 3);
        if (!opt.quiet && !opt.json_out) {
            fprintf(stderr, "flatflac batch done: %ld ok, %ld failed (exit %d)\n", bs.ok_cnt, bs.fail_cnt, final_rc);
        }
        sv_free(&files);
        ff_engine_global_shutdown();
        return final_rc;
    }

    /* Single file mode */
    if (!opt.in_place && !opt.output_path) {
        if (opt.dry_run) opt.output_path = (char *)"<dry-run>";
        else {
            fprintf(stderr, "flatflac: single file input requires -o <output.flac|-> or --in-place\n");
            ff_engine_global_shutdown();
            return 2;
        }
    }
    const char *out_p = opt.in_place ? opt.input_path : opt.output_path;
    int rc = process_one_file(&opt, opt.input_path, out_p, opt.workers);
    ff_engine_global_shutdown();
    return rc;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wargv) {
    SetConsoleOutputCP(CP_UTF8);
    char **argv = (char **)malloc((size_t)(argc + 1) * sizeof(char *));
    for (int i = 0; i < argc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, NULL, 0, NULL, NULL);
        argv[i] = (char *)malloc((size_t)n);
        WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, argv[i], n, NULL, NULL);
    }
    argv[argc] = NULL;
    int rc = flatflac_main(argc, argv);
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return rc;
}
#else
int main(int argc, char **argv) {
    return flatflac_main(argc, argv);
}
#endif
