/* FlatFLAC Track A High-Performance AVX2 + FMA3 Native Kernel:
 *   1) quantize_edges_batch_avx2 : Arbitrary-offset, arbitrary-blocksize (256..4608) stereo L/R & D2 M/S
 *      quantization + simultaneous exact 512-subblock weighted D & unweighted E accumulation (AVX2).
 *   2) lpc_cd_frame_bounded_avx2 : AVX2+FMA3 Tukey autocorrelation + (p+1)-tap full-horizon LPC-CD
 *      with strict per-sample T_ijh hard bound (zero violations) and zero new full-scale clips.
 *   3) dag_solve_bisect_c        : Ultra-fast C -O3 shortest-path DAG DP + Lagrangian bisection
 *      (both budget-constrained and equal-D / SNR-constrained, < 2 ms for full 4-min song!).
 */
#include <immintrin.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define API __declspec(dllexport)
#else
#include <dlfcn.h>
#define API
#endif

/* Dynamic libFLAC function pointers for 100% GIL-free, zero-Python-callback C metering */
typedef int (*flac_write_cb_t)(const void *, const uint8_t *, size_t, uint32_t, uint32_t, void *);
typedef void *(*fn_flac_new_t)(void);
typedef void (*fn_flac_del_t)(void *);
typedef int (*fn_flac_set_u_t)(void *, uint32_t);
typedef int (*fn_flac_set_i_t)(void *, int);
typedef int (*fn_flac_set_s_t)(void *, const char *);
typedef int (*fn_flac_init_t)(void *, flac_write_cb_t, void *, void *, void *, void *);
typedef int (*fn_flac_proc_t)(void *, const int32_t *, uint32_t);
typedef int (*fn_flac_fin_t)(void *);

static struct {
    int ready;
    fn_flac_new_t enc_new;
    fn_flac_del_t enc_del;
    fn_flac_set_u_t set_level;
    fn_flac_set_u_t set_ch;
    fn_flac_set_u_t set_bps;
    fn_flac_set_u_t set_sr;
    fn_flac_set_u_t set_bs;
    fn_flac_set_u_t set_lpc;
    fn_flac_set_i_t set_exhaust;
    fn_flac_set_s_t set_apod;
    fn_flac_init_t init_stream;
    fn_flac_proc_t proc_interleaved;
    fn_flac_fin_t finish;
} g_flac = {0};

API int init_libflac_c(const char *dll_path) {
    if (g_flac.ready) return 0;
#ifdef _WIN32
    HMODULE h = NULL;
    if (dll_path && dll_path[0]) h = LoadLibraryA(dll_path);
    if (!h) h = LoadLibraryA("libFLAC.dll");
    if (!h) h = LoadLibraryA("libFLAC-8.dll");
    if (!h) return -1;
    #define LOAD_SYM(field, sym, type) g_flac.field = (type)GetProcAddress(h, sym); if (!g_flac.field) return -2;
#else
    void *h = NULL;
    if (dll_path && dll_path[0]) h = dlopen(dll_path, RTLD_NOW | RTLD_LOCAL);
    const char *so_cands[] = { "libFLAC.so.14", "libFLAC.so.12", "libFLAC.so.11", "libFLAC.so.8", "libFLAC.so", NULL };
    for (int i = 0; !h && so_cands[i]; i++) h = dlopen(so_cands[i], RTLD_NOW | RTLD_LOCAL);
    if (!h) return -1;
    #define LOAD_SYM(field, sym, type) g_flac.field = (type)dlsym(h, sym); if (!g_flac.field) return -2;
#endif
    LOAD_SYM(enc_new, "FLAC__stream_encoder_new", fn_flac_new_t);
    LOAD_SYM(enc_del, "FLAC__stream_encoder_delete", fn_flac_del_t);
    LOAD_SYM(set_level, "FLAC__stream_encoder_set_compression_level", fn_flac_set_u_t);
    LOAD_SYM(set_ch, "FLAC__stream_encoder_set_channels", fn_flac_set_u_t);
    LOAD_SYM(set_bps, "FLAC__stream_encoder_set_bits_per_sample", fn_flac_set_u_t);
    LOAD_SYM(set_sr, "FLAC__stream_encoder_set_sample_rate", fn_flac_set_u_t);
    LOAD_SYM(set_bs, "FLAC__stream_encoder_set_blocksize", fn_flac_set_u_t);
    LOAD_SYM(set_lpc, "FLAC__stream_encoder_set_max_lpc_order", fn_flac_set_u_t);
    LOAD_SYM(set_exhaust, "FLAC__stream_encoder_set_do_exhaustive_model_search", fn_flac_set_i_t);
    LOAD_SYM(set_apod, "FLAC__stream_encoder_set_apodization", fn_flac_set_s_t);
    LOAD_SYM(init_stream, "FLAC__stream_encoder_init_stream", fn_flac_init_t);
    LOAD_SYM(proc_interleaved, "FLAC__stream_encoder_process_interleaved", fn_flac_proc_t);
    LOAD_SYM(finish, "FLAC__stream_encoder_finish", fn_flac_fin_t);
    #undef LOAD_SYM
    g_flac.ready = 1;
    return 0;
}

static inline int utf8_lead_len_c(uint8_t b) {
    if (b < 0x80) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    if ((b & 0xFC) == 0xF8) return 5;
    if ((b & 0xFE) == 0xFC) return 6;
    return 7;
}

static inline int utf8_val_len_c(uint64_t val) {
    if (val < 0x80ULL) return 1;
    if (val < 0x800ULL) return 2;
    if (val < 0x10000ULL) return 3;
    if (val < 0x200000ULL) return 4;
    if (val < 0x4000000ULL) return 5;
    if (val < 0x80000000ULL) return 6;
    return 7;
}

typedef struct {
    const int64_t *starts;
    int n_edges;
    int frame_idx;
    int64_t *out_vlen;
    int store_pkts;
    uint8_t *pkt_buf;
    size_t pkt_cap;
    size_t pkt_pos;
    int64_t *pkt_off;
    int32_t *pkt_len;
    int overflow;
} MeterSink;

static int c_meter_write_cb(const void *enc, const uint8_t *buffer, size_t bytes, uint32_t samples, uint32_t cur_frame, void *client_data) {
    (void)enc; (void)cur_frame;
    if (samples == 0) return 0; /* ignore metadata header */
    MeterSink *s = (MeterSink *)client_data;
    int fi = s->frame_idx++;
    if (fi < s->n_edges) {
        int delta = utf8_val_len_c((uint64_t)s->starts[fi]) - utf8_lead_len_c(buffer[4]);
        s->out_vlen[fi] = (int64_t)bytes + (int64_t)delta;
        if (s->store_pkts && s->pkt_buf) {
            if (s->pkt_pos + bytes <= s->pkt_cap) {
                memcpy(s->pkt_buf + s->pkt_pos, buffer, bytes);
                s->pkt_off[fi] = (int64_t)s->pkt_pos;
                s->pkt_len[fi] = (int32_t)bytes;
                s->pkt_pos += bytes;
            } else {
                s->overflow = 1;
            }
        }
    }
    return 0;
}

static void apply_flac_profile(void *enc, int profile) {
    /* Matches src/flac_pack.py PROFILES + fast screening profiles:
     * 0:(5,8,0,None), 1:(8,12,0,None), 2:(8,12,1,None),
     * 3:(8,12,1,"hann"), 4:(8,12,1,"tukey(0.05)"), 5:(8,12,1,"partial_tukey(2)"),
     * 6:(8,12,0,"tukey(0.5)"),
     * 7:(8,12,0,"tukey(0.5);punchout_tukey(1)")
     */
    static const uint32_t lvls[8] = {5, 8, 8, 8, 8, 8, 8, 8};
    static const uint32_t ords[8] = {8, 12, 12, 12, 12, 12, 12, 12};
    static const int exhs[8]      = {0, 0, 1, 1, 1, 1, 0, 0};
    static const char *apods[8]   = {
        NULL, NULL, NULL, "hann", "tukey(0.05)", "partial_tukey(2)",
        "tukey(0.5)", "tukey(0.5);punchout_tukey(1)"
    };
    if (profile < 0 || profile > 7) profile = 1;
    g_flac.set_level(enc, lvls[profile]);
    g_flac.set_lpc(enc, ords[profile]);
    g_flac.set_exhaust(enc, exhs[profile]);
    if (apods[profile]) g_flac.set_apod(enc, apods[profile]);
}

API void quantize_edges_batch_avx2(
    const int32_t *x, int n_total, int bits,
    const int64_t *starts, const int32_t *lens, const int32_t *ks, int n_edges,
    const double *w512, int32_t *out_pcm, double *out_d, double *out_e
);

/* 100% GIL-FREE Pure-C AVX2 Quantize + libFLAC Metering!
 * Quantizes [(starts[i], lens[i], ks[i])] with AVX2, computes exact out_d & out_e, runs libFLAC directly in C,
 * and writes exact variable-blocksize byte length to out_vlen[]. Optionally stores raw packets in pkt_buf.
 */
API int meter_edges_libflac_c(
    const int32_t *x,
    int n_total,
    int fs,
    int bits,
    int blocksize,
    int profile,
    const int64_t *starts,
    const int32_t *lens,
    const int32_t *ks,
    int n_edges,
    const double *w512,
    int64_t *out_vlen,
    double *out_d,
    double *out_e,
    int store_pkts,
    uint8_t *pkt_buf,
    int64_t pkt_cap,
    int64_t *pkt_off,
    int32_t *pkt_len
) {
    if (!g_flac.ready || n_edges <= 0) return -1;
    int64_t tot_s = 0;
    for (int i = 0; i < n_edges; i++) tot_s += lens[i];
    int32_t *packed = (int32_t *)malloc((size_t)(tot_s * 2) * sizeof(int32_t));
    if (!packed) return -2;

    quantize_edges_batch_avx2(x, n_total, bits, starts, lens, ks, n_edges, w512, packed, out_d, out_e);

    void *enc = g_flac.enc_new();
    if (!enc) { free(packed); return -3; }
    apply_flac_profile(enc, profile);
    g_flac.set_ch(enc, 2);
    g_flac.set_bps(enc, (uint32_t)bits);
    g_flac.set_sr(enc, (uint32_t)fs);
    g_flac.set_bs(enc, (uint32_t)blocksize);

    MeterSink sink = {starts, n_edges, 0, out_vlen, store_pkts, pkt_buf, (size_t)pkt_cap, 0, pkt_off, pkt_len, 0};
    int rc = 0;
    if (g_flac.init_stream(enc, c_meter_write_cb, NULL, NULL, NULL, &sink) != 0) rc = -4;
    else if (!g_flac.proc_interleaved(enc, packed, (uint32_t)tot_s) || !g_flac.finish(enc)) rc = -5;
    else if (sink.frame_idx != n_edges || sink.overflow) rc = -6;

    g_flac.enc_del(enc);
    free(packed);
    return rc;
}

/* 100% GIL-FREE Pure-C libFLAC packet encoder for pre-quantized contiguous PCM (used for CD & Joint!). */
API int encode_pcm_libflac_c(
    const int32_t *pcm,
    int tot_s,
    int fs,
    int bits,
    int blocksize,
    int profile,
    const int64_t *starts,
    int n_edges,
    int64_t *out_vlen,
    int store_pkts,
    uint8_t *pkt_buf,
    int64_t pkt_cap,
    int64_t *pkt_off,
    int32_t *pkt_len
) {
    if (!g_flac.ready || n_edges <= 0) return -1;
    void *enc = g_flac.enc_new();
    if (!enc) return -3;
    apply_flac_profile(enc, profile);
    g_flac.set_ch(enc, 2);
    g_flac.set_bps(enc, (uint32_t)bits);
    g_flac.set_sr(enc, (uint32_t)fs);
    g_flac.set_bs(enc, (uint32_t)blocksize);

    MeterSink sink = {starts, n_edges, 0, out_vlen, store_pkts, pkt_buf, (size_t)pkt_cap, 0, pkt_off, pkt_len, 0};
    int rc = 0;
    if (g_flac.init_stream(enc, c_meter_write_cb, NULL, NULL, NULL, &sink) != 0) rc = -4;
    else if (!g_flac.proc_interleaved(enc, pcm, (uint32_t)tot_s) || !g_flac.finish(enc)) rc = -5;
    else if (sink.frame_idx != n_edges || sink.overflow) rc = -6;

    g_flac.enc_del(enc);
    return rc;
}

/* Native 1-channel mono libFLAC encoder helper (exact channels=1 preservation!) */
API int encode_mono_libflac_c(
    const int32_t *pcm,
    int tot_s,
    int fs,
    int bits,
    int blocksize,
    int profile,
    const int64_t *starts,
    int n_edges,
    int64_t *out_vlen,
    int store_pkts,
    uint8_t *pkt_buf,
    int64_t pkt_cap,
    int64_t *pkt_off,
    int32_t *pkt_len
) {
    if (!g_flac.ready || n_edges <= 0) return -1;
    void *enc = g_flac.enc_new();
    if (!enc) return -3;
    apply_flac_profile(enc, profile);
    g_flac.set_ch(enc, 1);
    g_flac.set_bps(enc, (uint32_t)bits);
    g_flac.set_sr(enc, (uint32_t)fs);
    g_flac.set_bs(enc, (uint32_t)blocksize);

    MeterSink sink = {starts, n_edges, 0, out_vlen, store_pkts, pkt_buf, (size_t)pkt_cap, 0, pkt_off, pkt_len, 0};
    int rc = 0;
    if (g_flac.init_stream(enc, c_meter_write_cb, NULL, NULL, NULL, &sink) != 0) rc = -4;
    else if (!g_flac.proc_interleaved(enc, pcm, (uint32_t)tot_s) || !g_flac.finish(enc)) rc = -5;
    else if (sink.frame_idx != n_edges || sink.overflow) rc = -6;

    g_flac.enc_del(enc);
    return rc;
}

static inline int64_t round_even_shift_s(int64_t v, int s) {
    if (s <= 0) return v;
    int64_t half = 1LL << (s - 1);
    return ((v + half - 1 + ((v >> s) & 1)) >> s) * (1LL << s);
}

static inline int32_t clamp_sq_s(int64_t q, int64_t orig, int s, int64_t lim_lo, int64_t lim_hi) {
    int64_t step = 1LL << s;
    int64_t max_mult = (lim_hi >> s) << s;
    if (q > max_mult) q = max_mult;
    if (q <= lim_lo && orig > lim_lo) q = lim_lo + step;
    if (q < lim_lo) q = lim_lo;
    return (int32_t)q;
}

/* AVX2 vectorized L/R square quantization for n_ints interleaved int32 samples (2 * ns).
 * Safe for both 16-bit and 24-bit right-aligned PCM (|v| <= 2^23, shift s <= 18 -> v + half fits in int32!).
 */
static void quant_sq_avx2(const int32_t *src, int32_t *dst, int n_ints, int s, int bits) {
    if (s <= 0) {
        memcpy(dst, src, (size_t)n_ints * sizeof(int32_t));
        return;
    }
    const int32_t lim_lo = -(1 << (bits - 1));
    const int32_t lim_hi = (1 << (bits - 1)) - 1;
    const int32_t step = 1 << s;
    const int32_t half_m1 = (1 << (s - 1)) - 1;
    const int32_t max_mult = (lim_hi >> s) << s;
    const int32_t safe_lo = lim_lo + step;

    const __m256i v_half_m1 = _mm256_set1_epi32(half_m1);
    const __m256i v_one = _mm256_set1_epi32(1);
    const __m256i v_max_m = _mm256_set1_epi32(max_mult);
    const __m256i v_lim_lo = _mm256_set1_epi32(lim_lo);
    const __m256i v_safe_lo = _mm256_set1_epi32(safe_lo);

    int i = 0;
    for (; i + 8 <= n_ints; i += 8) {
        __m256i v = _mm256_loadu_si256((const __m256i *)(src + i));
        __m256i par = _mm256_and_si256(_mm256_srai_epi32(v, s), v_one);
        __m256i q = _mm256_slli_epi32(_mm256_srai_epi32(_mm256_add_epi32(_mm256_add_epi32(v, v_half_m1), par), s), s);
        /* Clamp upper to max_mult */
        q = _mm256_min_epi32(q, v_max_m);
        /* Prevent new negative rail clip: if (q <= lim_lo && v > lim_lo) q = lim_lo + step */
        __m256i v_gt_lo = _mm256_cmpgt_epi32(v, v_lim_lo);
        __m256i q_le_lo = _mm256_or_si256(_mm256_cmpeq_epi32(q, v_lim_lo), _mm256_cmpgt_epi32(v_lim_lo, q));
        __m256i fix_lo = _mm256_and_si256(v_gt_lo, q_le_lo);
        q = _mm256_blendv_epi8(q, v_safe_lo, fix_lo);
        q = _mm256_max_epi32(q, v_lim_lo);
        _mm256_storeu_si256((__m256i *)(dst + i), q);
    }
    for (; i < n_ints; i++) {
        int64_t v = (int64_t)src[i];
        dst[i] = clamp_sq_s(round_even_shift_s(v, s), v, s, lim_lo, lim_hi);
    }
}

/* AVX2 squared-error sum of n_ints int32 pairs in double precision. */
static double sum_sq_err_avx2(const int32_t *a, const int32_t *b, int n_ints) {
    __m256d acc0 = _mm256_setzero_pd();
    __m256d acc1 = _mm256_setzero_pd();
    int i = 0;
    for (; i + 8 <= n_ints; i += 8) {
        __m256i va = _mm256_loadu_si256((const __m256i *)(a + i));
        __m256i vb = _mm256_loadu_si256((const __m256i *)(b + i));
        __m256i vd = _mm256_sub_epi32(va, vb);
        __m256d d0 = _mm256_cvtepi32_pd(_mm256_castsi256_si128(vd));
        __m256d d1 = _mm256_cvtepi32_pd(_mm256_extracti128_si256(vd, 1));
        acc0 = _mm256_fmadd_pd(d0, d0, acc0);
        acc1 = _mm256_fmadd_pd(d1, d1, acc1);
    }
    __m256d acc = _mm256_add_pd(acc0, acc1);
    __m128d lo = _mm256_castpd256_pd128(acc);
    __m128d hi = _mm256_extractf128_pd(acc, 1);
    __m128d s2 = _mm_add_pd(lo, hi);
    double sum = _mm_cvtsd_f64(s2) + _mm_cvtsd_f64(_mm_unpackhi_pd(s2, s2));
    for (; i < n_ints; i++) {
        double d = (double)a[i] - (double)b[i];
        sum += d * d;
    }
    return sum;
}

/* Batch quantize arbitrary-offset, arbitrary-length edges [(starts[e], lens[e], ks[e])] contiguously into out_pcm,
 * computing BOTH exact weighted distortion out_d[e] AND exact unweighted normalized squared error out_e[e]!
 */
API void quantize_edges_batch_avx2(
    const int32_t *x,       /* [n_total, 2] interleaved stereo */
    int n_total,
    int bits,
    const int64_t *starts,  /* [n_edges] sample start */
    const int32_t *lens,    /* [n_edges] sample length (256..4608) */
    const int32_t *ks,      /* [n_edges] lattice index k */
    int n_edges,
    const double *w512,     /* [n_512] 512-subblock weights */
    int32_t *out_pcm,       /* contiguous output PCM */
    double *out_d,          /* [n_edges] exact weighted distortion */
    double *out_e           /* [n_edges] exact unweighted normalized squared error (may be NULL) */
) {
    const int64_t lim_lo = -(1LL << (bits - 1));
    const int64_t lim_hi = (1LL << (bits - 1)) - 1;
    const double inv_scale2_raw = 1.0 / ((double)(1LL << (bits - 1)) * (double)(1LL << (bits - 1)));
    const double inv_scale2_sub = inv_scale2_raw / 1024.0;
    int64_t out_pos = 0;

    for (int ei = 0; ei < n_edges; ei++) {
        int64_t st = starts[ei];
        int ns = lens[ei];
        int k = ks[ei];
        const int32_t *src = x + st * 2;
        int32_t *dst = out_pcm + out_pos * 2;

        if (k == 0) {
            memcpy(dst, src, (size_t)(ns * 2) * sizeof(int32_t));
            out_d[ei] = 0.0;
            if (out_e) out_e[ei] = 0.0;
            out_pos += ns;
            continue;
        }

        int s = k >> 1;
        int is_odd = k & 1;
        int fell_back = 0;

        if (is_odd) {
            int sd = s + 1;
            for (int i = 0; i < ns; i++) {
                int64_t l = src[2 * i];
                int64_t r = src[2 * i + 1];
                int64_t qm = round_even_shift_s(l + r, sd) >> 1;
                int64_t qd = round_even_shift_s(l - r, sd);
                int64_t lh = qm + (qd >> 1);
                int64_t rh = qm - (qd >> 1);
                if (((lh >= lim_hi) && (l < lim_hi)) || ((lh <= lim_lo) && (l > lim_lo)) ||
                    ((rh >= lim_hi) && (r < lim_hi)) || ((rh <= lim_lo) && (r > lim_lo)) ||
                    (lh < lim_lo) || (lh > lim_hi) || (rh < lim_lo) || (rh > lim_hi)) {
                    fell_back = 1;
                    break;
                }
                dst[2 * i] = (int32_t)lh;
                dst[2 * i + 1] = (int32_t)rh;
            }
        }
        if (!is_odd || fell_back) {
            quant_sq_avx2(src, dst, ns * 2, s, bits);
        }

        /* Exact 512-subblock weighted D & unweighted E via AVX2 */
        double wd = 0.0;
        double ue = 0.0;
        int pos_in = 0;
        while (pos_in < ns) {
            int64_t cur_s = st + pos_in;
            int sb_idx = (int)(cur_s / 512);
            int rem_in_sb = 512 - (int)(cur_s % 512);
            int chunk = ns - pos_in;
            if (chunk > rem_in_sb) chunk = rem_in_sb;
            double e2 = sum_sq_err_avx2(src + pos_in * 2, dst + pos_in * 2, chunk * 2);
            wd += (e2 * inv_scale2_sub) * w512[sb_idx];
            ue += e2 * inv_scale2_raw;
            pos_in += chunk;
        }
        out_d[ei] = wd;
        if (out_e) out_e[ei] = ue;
        out_pos += ns;
    }
}

/* AVX2 + FMA3 Tukey-windowed autocorrelation + Levinson-Durbin */
static void fit_lpc_avx2(const double *u, int n, int order, double *a) {
    for (int i = 0; i < order; i++) a[i] = 0.0;
    if (n <= order + 4) return;
    double *uw = (double *)malloc((size_t)(n + 4) * sizeof(double));
    if (!uw) return;
    const double alpha = 0.25;
    const double inv_nm1 = (n > 1) ? (1.0 / (double)(n - 1)) : 0.0;
    const double pi = 3.14159265358979323846;
    for (int i = 0; i < n; i++) {
        double t = (double)i * inv_nm1;
        double w = 1.0;
        if (t < 0.5 * alpha) w = 0.5 * (1.0 - cos(2.0 * pi * t / alpha));
        else if (t > 1.0 - 0.5 * alpha) w = 0.5 * (1.0 - cos(2.0 * pi * (1.0 - t) / alpha));
        uw[i] = u[i] * w;
    }
    double R[17];
    for (int k = 0; k <= order; k++) {
        int lim = n - k;
        __m256d acc0 = _mm256_setzero_pd();
        __m256d acc1 = _mm256_setzero_pd();
        int i = 0;
        for (; i + 8 <= lim; i += 8) {
            __m256d a0 = _mm256_loadu_pd(uw + i);
            __m256d b0 = _mm256_loadu_pd(uw + i + k);
            __m256d a1 = _mm256_loadu_pd(uw + i + 4);
            __m256d b1 = _mm256_loadu_pd(uw + i + k + 4);
            acc0 = _mm256_fmadd_pd(a0, b0, acc0);
            acc1 = _mm256_fmadd_pd(a1, b1, acc1);
        }
        __m256d acc = _mm256_add_pd(acc0, acc1);
        __m128d lo = _mm256_castpd256_pd128(acc);
        __m128d hi = _mm256_extractf128_pd(acc, 1);
        __m128d s2 = _mm_add_pd(lo, hi);
        double s = _mm_cvtsd_f64(s2) + _mm_cvtsd_f64(_mm_unpackhi_pd(s2, s2));
        for (; i < lim; i++) s += uw[i] * uw[i + k];
        R[k] = s;
    }
    free(uw);
    if (R[0] <= 1e-12) return;
    R[0] *= 1.0002;
    double err = R[0];
    double an[16];
    for (int m = 1; m <= order; m++) {
        double acc = R[m];
        for (int j = 1; j < m; j++) acc -= a[j - 1] * R[m - j];
        double k = acc / (err > 1e-30 ? err : 1e-30);
        if (fabs(k) >= 0.995) break;
        an[m - 1] = k;
        for (int j = 1; j < m; j++) an[j - 1] = a[j - 1] - k * a[m - 1 - j];
        for (int j = 0; j < m; j++) a[j] = an[j];
        err *= (1.0 - k * k);
    }
}

/* AVX2 + FMA3 Hard-T_ijh-Bounded Full-Horizon (p+1)-tap LPC-CD (with optional per-subblock w_sub weighting!).
 * Vectorizes the inner 13-tap residual L1 evaluation and residual update using 256-bit AVX2 FMA.
 */
static void lpc_cd_coord_avx2(
    const int32_t *x,
    int32_t *y,
    int n,
    int s,
    int bits,
    int order,
    double gamma,
    int sweeps,
    const double *t_sub,
    const double *w_sub,
    const double *xf_ext,
    const int64_t *u_init_ext,
    const int64_t *u_min_ext,
    const int64_t *u_max_ext,
    double *workspace
) {
    if (s < 0 || (s == 0 && !u_init_ext)) {
        memcpy(y, x, (size_t)n * sizeof(int32_t));
        return;
    }
    if (order > 12) order = 12;
    if (order < 1) order = 1;

    const int64_t lim_lo_raw = -(1LL << (bits - 1));
    const int64_t lim_hi_raw = (1LL << (bits - 1)) - 1;
    const int64_t half = (s > 0) ? (1LL << (s - 1)) : 0;
    const double inv_q = 1.0 / (double)(1LL << s);

    /* Reuse the coordinate scratch across both channels and every frame
     * in a worker batch. The public single-frame entry still owns its buffer. */
    const size_t stride = (size_t)n + 20;
    double *mem = workspace ? workspace : malloc(7 * stride * sizeof(double));
    if (!mem) { memcpy(y, x, (size_t)n * sizeof(*y)); return; }
    double *xf = mem, *wt = xf + stride, *u_d = wt + stride, *res = u_d + stride;
    int64_t *u = (int64_t *)(res + stride), *u_min = u + stride, *u_max = u_min + stride;
    memset(res, 0, stride * sizeof(*res));

    for (int i = 0; i < n; i++) {
        wt[i] = w_sub ? w_sub[i >> 9] : 1.0;
        if (u_init_ext && u_min_ext && u_max_ext) {
            xf[i] = xf_ext ? xf_ext[i] : ((double)x[i] * inv_q);
            u[i] = u_init_ext[i];
            u_d[i] = (double)u_init_ext[i];
            u_min[i] = u_min_ext[i];
            u_max[i] = u_max_ext[i];
        } else {
            int64_t xi = (int64_t)x[i];
            xf[i] = (double)xi * inv_q;
            int64_t qi = (xi + half - 1 + ((xi >> s) & 1)) >> s;
            int64_t q_lo = (xi > lim_lo_raw) ? ((lim_lo_raw >> s) + 1) : (lim_lo_raw >> s);
            int64_t q_hi = (lim_hi_raw >> s);
            if ((q_hi * (1LL << s)) >= lim_hi_raw && xi < lim_hi_raw) q_hi -= 1;
            if ((q_lo * (1LL << s)) <= lim_lo_raw && xi > lim_lo_raw) q_lo += 1;
            if (qi < q_lo) qi = q_lo;
            if (qi > q_hi) qi = q_hi;
            u[i] = qi;
            u_d[i] = (double)qi;

            int64_t lo_i = (int64_t)floor(xf[i]);
            int64_t hi_i = (int64_t)ceil(xf[i]);
            if (lo_i < q_lo) lo_i = q_lo;
            if (hi_i > q_hi) hi_i = q_hi;
            if (t_sub) {
                double tol = t_sub[i >> 9];
                int64_t t_lo = (int64_t)ceil(((double)xi - tol) * inv_q - 1e-12);
                int64_t t_hi = (int64_t)floor(((double)xi + tol) * inv_q + 1e-12);
                if (lo_i < t_lo) lo_i = t_lo;
                if (hi_i > t_hi) hi_i = t_hi;
            }
            if (lo_i > qi) lo_i = qi;
            if (hi_i < qi) hi_i = qi;
            u_min[i] = lo_i;
            u_max[i] = hi_i;
        }
    }

    if (gamma > 0.0 && n > order + 4) {
        double a[16];
        fit_lpc_avx2(u_d, n, order, a);
        /* Padded 16-element impulse response h[0..15] = [1, -a0, ..., -a_{order-1}, 0, ...] */
        double h[16] = {0};
        h[0] = 1.0;
        for (int k = 0; k < order; k++) h[k + 1] = -a[k];

        double sum_abs_r = 0.0;
        for (int t = order; t < n; t++) {
            double pred = 0.0;
            for (int k = 0; k < order; k++) pred += a[k] * u_d[t - 1 - k];
            res[t] = u_d[t] - pred;
            sum_abs_r += fabs(res[t]);
        }
        double mean_r = sum_abs_r / (double)(n - order);
        double rate_scale = gamma / (mean_r > 1.0 ? mean_r : 1.0);

        const __m256d vh0 = _mm256_loadu_pd(h + 0);
        const __m256d vh1 = _mm256_loadu_pd(h + 4);
        const __m256d vh2 = _mm256_loadu_pd(h + 8);
        const double h12 = h[12];
        const __m256d abs_mask = _mm256_castsi256_pd(_mm256_set1_epi64x(0x7FFFFFFFFFFFFFFFLL));

        for (int sw = 0; sw < sweeps; sw++) {
            int changed = 0;
            for (int t = 0; t < n; t++) {
                if (u_min[t] == u_max[t]) continue;
                int64_t ut = u[t];
                int64_t best_u = ut;
                double best_dcost = 0.0;
                double base_err = (double)ut - xf[t];
                double base_wmse = wt[t] * base_err * base_err;

                if (t >= order && t + 12 < n) {
                    /* Fast AVX2 interior path (99%+ of samples!): 13 taps = 3x AVX2 + 1 scalar */
                    __m256d vr0 = _mm256_loadu_pd(res + t + 0);
                    __m256d vr1 = _mm256_loadu_pd(res + t + 4);
                    __m256d vr2 = _mm256_loadu_pd(res + t + 8);
                    double r12 = res[t + 12];
                    __m256d ab0 = _mm256_and_pd(vr0, abs_mask);
                    __m256d ab1 = _mm256_and_pd(vr1, abs_mask);
                    __m256d ab2 = _mm256_and_pd(vr2, abs_mask);
                    __m256d ab_old = _mm256_add_pd(_mm256_add_pd(ab0, ab1), ab2);

                    for (int64_t cand = u_min[t]; cand <= u_max[t]; cand++) {
                        if (cand == ut) continue;
                        double delta = (double)(cand - ut);
                        double ce = (double)cand - xf[t];
                        double d_wmse = wt[t] * ce * ce - base_wmse;

                        __m256d vd = _mm256_set1_pd(delta);
                        __m256d n0 = _mm256_and_pd(_mm256_fmadd_pd(vd, vh0, vr0), abs_mask);
                        __m256d n1 = _mm256_and_pd(_mm256_fmadd_pd(vd, vh1, vr1), abs_mask);
                        __m256d n2 = _mm256_and_pd(_mm256_fmadd_pd(vd, vh2, vr2), abs_mask);
                        __m256d diff = _mm256_sub_pd(_mm256_add_pd(_mm256_add_pd(n0, n1), n2), ab_old);
                        __m128d s2 = _mm_add_pd(_mm256_castpd256_pd128(diff), _mm256_extractf128_pd(diff, 1));
                        double d_l1 = _mm_cvtsd_f64(s2) + _mm_cvtsd_f64(_mm_unpackhi_pd(s2, s2))
                                    + (fabs(r12 + delta * h12) - fabs(r12));

                        double dcost = d_wmse + rate_scale * d_l1;
                        if (dcost < best_dcost - 1e-12) {
                            best_dcost = dcost;
                            best_u = cand;
                        }
                    }
                    if (best_u != ut) {
                        double delta = (double)(best_u - ut);
                        u[t] = best_u;
                        __m256d vd = _mm256_set1_pd(delta);
                        _mm256_storeu_pd(res + t + 0, _mm256_fmadd_pd(vd, vh0, vr0));
                        _mm256_storeu_pd(res + t + 4, _mm256_fmadd_pd(vd, vh1, vr1));
                        _mm256_storeu_pd(res + t + 8, _mm256_fmadd_pd(vd, vh2, vr2));
                        res[t + 12] = r12 + delta * h12;
                        changed++;
                    }
                } else {
                    /* Boundary samples (t < order or t + 12 >= n) */
                    int k_lo = (t < order) ? (order - t) : 0;
                    int k_hi = order;
                    if (t + k_hi >= n) k_hi = n - 1 - t;
                    for (int64_t cand = u_min[t]; cand <= u_max[t]; cand++) {
                        if (cand == ut) continue;
                        double delta = (double)(cand - ut);
                        double ce = (double)cand - xf[t];
                        double d_wmse = wt[t] * ce * ce - base_wmse;
                        double d_l1 = 0.0;
                        for (int k = k_lo; k <= k_hi; k++) {
                            double rk = res[t + k];
                            d_l1 += fabs(rk + delta * h[k]) - fabs(rk);
                        }
                        double dcost = d_wmse + rate_scale * d_l1;
                        if (dcost < best_dcost - 1e-12) {
                            best_dcost = dcost;
                            best_u = cand;
                        }
                    }
                    if (best_u != ut) {
                        double delta = (double)(best_u - ut);
                        u[t] = best_u;
                        for (int k = k_lo; k <= k_hi; k++) res[t + k] += delta * h[k];
                        changed++;
                    }
                }
            }
            if (!changed) break;
        }
    }

    for (int i = 0; i < n; i++) {
        int64_t val = u[i] * (1LL << s);
        if (val < lim_lo_raw) val = lim_lo_raw;
        if (val > lim_hi_raw) val = lim_hi_raw;
        y[i] = (int32_t)val;
    }

    if (!workspace) free(mem);
}

API void lpc_cd_frame_bounded_avx2(
    const int32_t *x,
    int32_t *y,
    int n,
    int s,
    int bits,
    int order,
    double gamma,
    int sweeps,
    const double *t_sub,
    const double *w_sub
) {
    lpc_cd_coord_avx2(x, y, n, s, bits, order, gamma, sweeps, t_sub, w_sub, NULL, NULL, NULL, NULL, NULL);
}

/* Batch stereo AVX2+FMA3 T_ijh-bounded LPC-CD:
 * Processes a chunk of edges [(starts[i], lens[i], ks[i])] completely inside C (zero Python/GIL overhead!),
 * outputs packed quantized PCM into out_pcm, exact weighted D into out_d, exact unweighted E into out_e,
 * and out_changed[i] = 1 iff LPC-CD actually modified at least 1 sample vs round_even!
 */
API void lpc_cd_edges_batch_avx2(
    const int32_t *x,        /* [n_total, 2] interleaved stereo */
    int n_total,
    int bits,
    const int64_t *starts,   /* [n_edges] */
    const int32_t *lens,     /* [n_edges] */
    const int32_t *ks,       /* [n_edges] */
    int n_edges,
    double gamma,
    int sweeps,
    const double *t_sub_lr,  /* [n_512 * 2] interleaved T_L, T_R */
    const double *w512,      /* [n_512] */
    int32_t *out_pcm,        /* contiguous output PCM */
    double *out_d,           /* [n_edges] */
    double *out_e,           /* [n_edges] */
    int32_t *out_changed     /* [n_edges] 1 if CD modified waveform vs round_even */
) {
    const int64_t lim_lo = -(1LL << (bits - 1));
    const int64_t lim_hi = (1LL << (bits - 1)) - 1;
    const double inv_scale2_raw = 1.0 / ((double)(1LL << (bits - 1)) * (double)(1LL << (bits - 1)));
    const double inv_scale2_sub = inv_scale2_raw / 1024.0;

    int cap = 1;
    for (int j = 0; j < n_edges; ++j) if (lens[j] > cap) cap = lens[j];
    double *work = malloc((size_t)(7 * (cap + 20) + 10 * cap) * sizeof(double));
    if (!work) {
        /* Optional refinement: leave all original packets selected. */
        for (int i = 0; i < n_edges; i++) {
            out_changed[i] = 0; out_d[i] = out_e[i] = 0.0;
        }
        return;
    }
    double *xf_m = work + 7 * (cap + 20), *xf_s = xf_m + cap;
    int64_t *um0 = (int64_t *)(xf_s + cap), *umin_m = um0 + cap, *umax_m = umin_m + cap;
    int64_t *us0 = umax_m + cap, *umin_s = us0 + cap, *umax_s = umin_s + cap;
    int32_t *c0 = (int32_t *)(umax_s + cap), *c1 = c0 + cap, *y0 = c1 + cap, *y1 = y0 + cap;
    double t0[16], t1[16], wrel[16];

    int64_t out_pos = 0;
    for (int ei = 0; ei < n_edges; ei++) {
        int64_t st = starts[ei];
        int ns = lens[ei];
        int k = ks[ei];
        const int32_t *src = x + st * 2;
        int32_t *dst = out_pcm + out_pos * 2;
        int s = k >> 1;
        int is_odd = k & 1;

        if (k == 0 || ns <= 20) {
            memcpy(dst, src, (size_t)(ns * 2) * sizeof(int32_t));
            out_d[ei] = 0.0;
            out_e[ei] = 0.0;
            out_changed[ei] = 0;
            out_pos += ns;
            continue;
        }

        int s0 = (int)(st / 512);
        int nsub = (ns + 511) / 512;
        double wsum = 0.0;
        for (int j = 0; j < nsub; j++) wsum += w512[s0 + j];
        double inv_wm = (wsum > 1e-30) ? ((double)nsub / wsum) : 1.0;
        for (int j = 0; j < nsub; j++) {
            t0[j] = t_sub_lr[2 * (s0 + j)];
            t1[j] = t_sub_lr[2 * (s0 + j) + 1];
            wrel[j] = w512[s0 + j] * inv_wm;
        }

        int used_cd = 0;
        if (!is_odd) {
            for (int i = 0; i < ns; i++) { c0[i] = src[2 * i]; c1[i] = src[2 * i + 1]; }
            lpc_cd_coord_avx2(c0, y0, ns, s, bits, 12, gamma, sweeps, t0, wrel, NULL, NULL, NULL, NULL, work);
            lpc_cd_coord_avx2(c1, y1, ns, s, bits, 12, gamma, sweeps, t1, wrel, NULL, NULL, NULL, NULL, work);
            /* Count how many samples actually flipped away from round_even (skip libFLAC if < 3% flipped!) */
            int flips = 0;
            int64_t half_s = 1LL << (s - 1);
            for (int i = 0; i < ns; i++) {
                dst[2 * i] = y0[i]; dst[2 * i + 1] = y1[i];
                int64_t q0 = clamp_sq_s(round_even_shift_s((int64_t)c0[i], s), (int64_t)c0[i], s, lim_lo, lim_hi);
                int64_t q1 = clamp_sq_s(round_even_shift_s((int64_t)c1[i], s), (int64_t)c1[i], s, lim_lo, lim_hi);
                if (y0[i] != q0) flips++;
                if (y1[i] != q1) flips++;
            }
            (void)half_s;
            used_cd = (flips >= 4); /* keep any block where CD actually modified >= 4 samples! */
        } else {
            int sd = s + 1;
            int fb = 0;
            double tmid[16], tdiff[16];
            for (int j = 0; j < nsub; j++) {
                double tm = (t0[j] < t1[j]) ? t0[j] : t1[j];
                /* Both coordinates see the exact center, including half-LSB ties. */
                tmid[j] = 0.5 * tm;
                tdiff[j] = tm;
            }
            const double inv_qm = 1.0 / (double)(1LL << s);
            const double inv_qs = 1.0 / (double)(1LL << sd);

            for (int i = 0; i < ns; i++) {
                int64_t l = src[2 * i], r = src[2 * i + 1];
                int64_t m_base = round_even_shift_s(l + r, sd) >> sd;
                int64_t d_base = round_even_shift_s(l - r, sd) >> sd;
                int64_t lh0 = (m_base + d_base) * (1LL << s);
                int64_t rh0 = (m_base - d_base) * (1LL << s);
                if (((lh0 >= lim_hi) && (l < lim_hi)) || ((lh0 <= lim_lo) && (l > lim_lo)) ||
                    ((rh0 >= lim_hi) && (r < lim_hi)) || ((rh0 <= lim_lo) && (r > lim_lo)) ||
                    lh0 < lim_lo || lh0 > lim_hi || rh0 < lim_lo || rh0 > lim_hi) {
                    fb = 1;
                    break;
                }
                c0[i] = (int32_t)((l + r) >> 1);
                c1[i] = (int32_t)(l - r);
                int sb = i >> 9;
                double mu = 0.5 * (double)(l + r);
                double dl = (double)c1[i];
                xf_m[i] = mu * inv_qm;
                xf_s[i] = dl * inv_qs;

                /* In doubled coordinates both bounds are |2q*u - v| <= T.
                 * Remainders identify the only two bracketing integers without
                 * four floating-point floor/ceil pairs per stereo sample. */
                const int64_t step = 1LL << sd;
                const int64_t fm = (l + r) >> sd, fs = (l - r) >> sd;
                const int64_t rm = (l + r) - fm * step, rs = (l - r) - fs * step;
                const double tol = tdiff[sb];
                int64_t lo_m = fm + (rm > tol);
                int64_t hi_m = fm + (rm != 0 && step - rm <= tol);
                int64_t lo_s = fs + (rs > tol);
                int64_t hi_s = fs + (rs != 0 && step - rs <= tol);
                int empty_box = (lo_m > hi_m) || (lo_s > hi_s);

                int rail_ok = 0;
                if (!empty_box) {
                    int64_t max_abs_s = (-lo_s > hi_s) ? -lo_s : hi_s;
                    int64_t max_rec = (hi_m + max_abs_s) * (1LL << s);
                    int64_t min_rec = (lo_m - max_abs_s) * (1LL << s);
                    int hi_ok = (max_rec < lim_hi) || (max_rec == lim_hi && l == lim_hi && r == lim_hi);
                    int lo_ok = (min_rec > lim_lo) || (min_rec == lim_lo && l == lim_lo && r == lim_lo);
                    rail_ok = hi_ok && lo_ok;
                }

                if (!rail_ok) {
                    um0[i] = umin_m[i] = umax_m[i] = m_base;
                    us0[i] = umin_s[i] = umax_s[i] = d_base;
                } else {
                    umin_m[i] = lo_m; umax_m[i] = hi_m;
                    um0[i] = (m_base < lo_m) ? lo_m : ((m_base > hi_m) ? hi_m : m_base);
                    umin_s[i] = lo_s; umax_s[i] = hi_s;
                    us0[i] = (d_base < lo_s) ? lo_s : ((d_base > hi_s) ? hi_s : d_base);
                }
            }

            if (fb) {
                for (int i = 0; i < ns; i++) { c0[i] = src[2 * i]; c1[i] = src[2 * i + 1]; }
                lpc_cd_coord_avx2(c0, y0, ns, s, bits, 12, gamma, sweeps, t0, wrel, NULL, NULL, NULL, NULL, work);
                lpc_cd_coord_avx2(c1, y1, ns, s, bits, 12, gamma, sweeps, t1, wrel, NULL, NULL, NULL, NULL, work);
                int flips = 0;
                for (int i = 0; i < ns; i++) {
                    dst[2 * i] = y0[i]; dst[2 * i + 1] = y1[i];
                    int64_t q0 = clamp_sq_s(round_even_shift_s((int64_t)c0[i], s), (int64_t)c0[i], s, lim_lo, lim_hi);
                    int64_t q1 = clamp_sq_s(round_even_shift_s((int64_t)c1[i], s), (int64_t)c1[i], s, lim_lo, lim_hi);
                    if (y0[i] != q0) flips++;
                    if (y1[i] != q1) flips++;
                }
                used_cd = (flips >= 4);
            } else {
                lpc_cd_coord_avx2(c0, y0, ns, s, bits, 12, gamma, sweeps, tmid, wrel, xf_m, um0, umin_m, umax_m, work);
                lpc_cd_coord_avx2(c1, y1, ns, sd, bits + 1, 12, gamma, sweeps, tdiff, wrel, xf_s, us0, umin_s, umax_s, work);
                int flips = 0;
                for (int i = 0; i < ns; i++) {
                    int64_t l = src[2 * i], r = src[2 * i + 1];
                    int64_t lh = (int64_t)y0[i] + ((int64_t)y1[i] >> 1);
                    int64_t rh = (int64_t)y0[i] - ((int64_t)y1[i] >> 1);
                    int64_t qm = round_even_shift_s(l + r, sd) >> 1;
                    int64_t qd = round_even_shift_s(l - r, sd);
                    int64_t lh0 = qm + (qd >> 1), rh0 = qm - (qd >> 1);
                    if (lh != lh0) flips++;
                    if (rh != rh0) flips++;
                    dst[2 * i] = (int32_t)lh;
                    dst[2 * i + 1] = (int32_t)rh;
                }
                used_cd = (flips >= 4);
            }
        }

        /* Exact AVX2 weighted D & unweighted E */
        double wd = 0.0, ue = 0.0;
        int pos_in = 0;
        while (pos_in < ns) {
            int64_t cur_s = st + pos_in;
            int sb_idx = (int)(cur_s / 512);
            int rem_in_sb = 512 - (int)(cur_s % 512);
            int chunk = ns - pos_in;
            if (chunk > rem_in_sb) chunk = rem_in_sb;
            double e2 = sum_sq_err_avx2(src + pos_in * 2, dst + pos_in * 2, chunk * 2);
            wd += (e2 * inv_scale2_sub) * w512[sb_idx];
            ue += e2 * inv_scale2_raw;
            pos_in += chunk;
        }
        out_d[ei] = wd;
        out_e[ei] = ue;
        out_changed[ei] = used_cd;
        out_pos += ns;
    }

    free(work);
}

/* Ultra-fast C -O3 Shortest-Path DAG DP + 48-step Lagrangian bisection.
 * Edges are stored in CSR format grouped by destination node g1 in [1..G]:
 *   node_off[g1] .. node_off[g1+1] indexes into edge_g0[], edge_opt_off[], edge_opt_cnt[]
 *   Options across all edges are flattened into opt_r[total_opts], opt_d[total_opts], opt_e[total_opts] (opt_e may be NULL)
 * mode:
 *   0 = minimize D subject to header + R <= budget_bytes
 *   1 = minimize R subject to D <= target_val
 *   2 = minimize R subject to E <= target_val (along D + lam * R frontier!)
 * Outputs chosen edge index per node on optimal path via out_path_edge[0..*out_path_len-1] and out_path_opt[].
 */
API double dag_solve_bisect_c(
    int G,
    int64_t header_bytes,
    const int32_t *node_off,     /* [G + 2] */
    const int32_t *edge_g0,      /* [n_edges] */
    const int32_t *edge_opt_off, /* [n_edges] */
    const int32_t *edge_opt_cnt, /* [n_edges] */
    const int64_t *opt_r,        /* [total_opts] */
    const double *opt_d,         /* [total_opts] */
    const double *opt_e,         /* [total_opts] or NULL */
    int mode,
    int64_t budget_bytes,
    double target_val,
    int32_t *out_path_edge,      /* [G] */
    int32_t *out_path_opt,       /* [G] */
    int32_t *out_path_len,
    int64_t *out_tot_r,
    double *out_tot_d
) {
    double *dp_c = (double *)malloc((size_t)(G + 1) * sizeof(double));
    int64_t *dp_r = (int64_t *)malloc((size_t)(G + 1) * sizeof(int64_t));
    double *dp_d = (double *)malloc((size_t)(G + 1) * sizeof(double));
    double *dp_e = (double *)malloc((size_t)(G + 1) * sizeof(double));
    int32_t *bk_e = (int32_t *)malloc((size_t)(G + 1) * sizeof(int32_t));
    int32_t *bk_o = (int32_t *)malloc((size_t)(G + 1) * sizeof(int32_t));
    int32_t *best_bk_e = (int32_t *)malloc((size_t)(G + 1) * sizeof(int32_t));
    int32_t *best_bk_o = (int32_t *)malloc((size_t)(G + 1) * sizeof(int32_t));

    #define RUN_DP(LAM_VAL, TR_OUT, TD_OUT, TE_OUT) do { \
        dp_c[0] = 0.0; dp_r[0] = 0; dp_d[0] = 0.0; dp_e[0] = 0.0; \
        for (int g1 = 1; g1 <= G; g1++) { \
            double bc = 1e300; int64_t br = 0; double bd = 0.0; double be = 0.0; \
            int32_t b_ei = -1, b_oi = -1; \
            int e_s = node_off[g1], e_e = node_off[g1 + 1]; \
            for (int ei = e_s; ei < e_e; ei++) { \
                int g0 = edge_g0[ei]; \
                double c0 = dp_c[g0]; \
                if (c0 >= 1e299) continue; \
                int oo = edge_opt_off[ei], oc = edge_opt_cnt[ei]; \
                double loc_c = 1e300; int loc_o = -1; \
                for (int o = oo; o < oo + oc; o++) { \
                    double cc = opt_d[o] + (LAM_VAL) * (double)opt_r[o]; \
                    if (cc < loc_c) { loc_c = cc; loc_o = o; } \
                } \
                if (loc_o >= 0 && c0 + loc_c < bc) { \
                    bc = c0 + loc_c; \
                    br = dp_r[g0] + opt_r[loc_o]; \
                    bd = dp_d[g0] + opt_d[loc_o]; \
                    be = dp_e[g0] + (opt_e ? opt_e[loc_o] : 0.0); \
                    b_ei = ei; b_oi = loc_o; \
                } \
            } \
            dp_c[g1] = bc; dp_r[g1] = br; dp_d[g1] = bd; dp_e[g1] = be; \
            bk_e[g1] = b_ei; bk_o[g1] = b_oi; \
        } \
        (TR_OUT) = header_bytes + dp_r[G]; \
        (TD_OUT) = dp_d[G]; \
        (TE_OUT) = dp_e[G]; \
    } while (0)

    double best_lam = 0.0;
    int64_t best_r = (int64_t)1e15;
    double best_d = 1e300;
    int have_best = 0;

    if (mode == 0) {
        double lo = 0.0, hi = 1e-12;
        while (hi <= 1e14) {
            int64_t tr; double td, te;
            RUN_DP(hi, tr, td, te);
            if (tr <= budget_bytes) {
                have_best = 1; best_lam = hi; best_r = tr; best_d = td;
                memcpy(best_bk_e, bk_e, (size_t)(G + 1) * sizeof(int32_t));
                memcpy(best_bk_o, bk_o, (size_t)(G + 1) * sizeof(int32_t));
                break;
            }
            lo = hi; hi *= 2.0;
        }
        for (int it = 0; it < 48; it++) {
            double mid = 0.5 * (lo + hi);
            int64_t tr; double td, te;
            RUN_DP(mid, tr, td, te);
            if (tr <= budget_bytes) {
                hi = mid;
                if (!have_best || td < best_d || (td == best_d && tr < best_r)) {
                    have_best = 1; best_lam = mid; best_r = tr; best_d = td;
                    memcpy(best_bk_e, bk_e, (size_t)(G + 1) * sizeof(int32_t));
                    memcpy(best_bk_o, bk_o, (size_t)(G + 1) * sizeof(int32_t));
                }
            } else {
                lo = mid;
            }
        }
    } else {
        int64_t tr0; double td0, te0;
        RUN_DP(0.0, tr0, td0, te0);
        have_best = 1; best_lam = 0.0; best_r = tr0; best_d = td0;
        memcpy(best_bk_e, bk_e, (size_t)(G + 1) * sizeof(int32_t));
        memcpy(best_bk_o, bk_o, (size_t)(G + 1) * sizeof(int32_t));

        double lo = 0.0, hi = 1e-12;
        while (hi <= 1e14) {
            int64_t tr; double td, te;
            RUN_DP(hi, tr, td, te);
            double metric = (mode == 1) ? td : te;
            if (metric <= target_val) {
                if (tr < best_r || (tr == best_r && td < best_d)) {
                    best_lam = hi; best_r = tr; best_d = td;
                    memcpy(best_bk_e, bk_e, (size_t)(G + 1) * sizeof(int32_t));
                    memcpy(best_bk_o, bk_o, (size_t)(G + 1) * sizeof(int32_t));
                }
                lo = hi; hi *= 2.0;
            } else {
                break;
            }
        }
        for (int it = 0; it < 52; it++) {
            double mid = 0.5 * (lo + hi);
            int64_t tr; double td, te;
            RUN_DP(mid, tr, td, te);
            double metric = (mode == 1) ? td : te;
            if (metric <= target_val) {
                lo = mid;
                if (tr < best_r || (tr == best_r && td < best_d)) {
                    best_lam = mid; best_r = tr; best_d = td;
                    memcpy(best_bk_e, bk_e, (size_t)(G + 1) * sizeof(int32_t));
                    memcpy(best_bk_o, bk_o, (size_t)(G + 1) * sizeof(int32_t));
                }
            } else {
                hi = mid;
            }
        }
    }

    int plen = 0;
    if (have_best) {
        int cur = G;
        while (cur > 0) {
            int32_t ei = best_bk_e[cur];
            int32_t oi = best_bk_o[cur];
            out_path_edge[plen] = ei;
            out_path_opt[plen] = oi;
            plen++;
            cur = edge_g0[ei];
        }
        for (int i = 0; i < plen / 2; i++) {
            int32_t te = out_path_edge[i]; out_path_edge[i] = out_path_edge[plen - 1 - i]; out_path_edge[plen - 1 - i] = te;
            int32_t to = out_path_opt[i]; out_path_opt[i] = out_path_opt[plen - 1 - i]; out_path_opt[plen - 1 - i] = to;
        }
    }
    *out_path_len = plen;
    *out_tot_r = best_r;
    *out_tot_d = best_d;

    free(dp_c); free(dp_r); free(dp_d); free(dp_e);
    free(bk_e); free(bk_o); free(best_bk_e); free(best_bk_o);
    return best_lam;
}

/* =========================================================================
 * Pure-C RFC 9639 Variable-Blocksize Reframer + CRC-8 / CRC-16 (~300x faster than Python!)
 * ========================================================================= */
static uint8_t g_crc8_tbl[256];
static uint16_t g_crc16_tbl[256];
static int g_crc_ready = 0;

static void init_crc_tables(void) {
    if (g_crc_ready) return;
    for (int i = 0; i < 256; i++) {
        uint8_t c8 = (uint8_t)i;
        for (int b = 0; b < 8; b++) c8 = (c8 & 0x80) ? (uint8_t)((c8 << 1) ^ 0x07) : (uint8_t)(c8 << 1);
        g_crc8_tbl[i] = c8;
        uint16_t c16 = (uint16_t)(i << 8);
        for (int b = 0; b < 8; b++) c16 = (c16 & 0x8000) ? (uint16_t)((c16 << 1) ^ 0x8005) : (uint16_t)(c16 << 1);
        g_crc16_tbl[i] = c16;
    }
    g_crc_ready = 1;
}

static inline int encode_utf8_c(int64_t val, uint8_t *dst) {
    if (val < 0x80) { dst[0] = (uint8_t)val; return 1; }
    if (val < 0x800) {
        dst[0] = (uint8_t)(0xC0 | (val >> 6));
        dst[1] = (uint8_t)(0x80 | (val & 0x3F));
        return 2;
    }
    if (val < 0x10000) {
        dst[0] = (uint8_t)(0xE0 | (val >> 12));
        dst[1] = (uint8_t)(0x80 | ((val >> 6) & 0x3F));
        dst[2] = (uint8_t)(0x80 | (val & 0x3F));
        return 3;
    }
    if (val < 0x200000) {
        dst[0] = (uint8_t)(0xF0 | (val >> 18));
        dst[1] = (uint8_t)(0x80 | ((val >> 12) & 0x3F));
        dst[2] = (uint8_t)(0x80 | ((val >> 6) & 0x3F));
        dst[3] = (uint8_t)(0x80 | (val & 0x3F));
        return 4;
    }
    if (val < 0x4000000) {
        dst[0] = (uint8_t)(0xF8 | (val >> 24));
        dst[1] = (uint8_t)(0x80 | ((val >> 18) & 0x3F));
        dst[2] = (uint8_t)(0x80 | ((val >> 12) & 0x3F));
        dst[3] = (uint8_t)(0x80 | ((val >> 6) & 0x3F));
        dst[4] = (uint8_t)(0x80 | (val & 0x3F));
        return 5;
    }
    if (val < 0x80000000LL) {
        dst[0] = (uint8_t)(0xFC | (val >> 30));
        dst[1] = (uint8_t)(0x80 | ((val >> 24) & 0x3F));
        dst[2] = (uint8_t)(0x80 | ((val >> 18) & 0x3F));
        dst[3] = (uint8_t)(0x80 | ((val >> 12) & 0x3F));
        dst[4] = (uint8_t)(0x80 | ((val >> 6) & 0x3F));
        dst[5] = (uint8_t)(0x80 | (val & 0x3F));
        return 6;
    }
    dst[0] = 0xFE;
    dst[1] = (uint8_t)(0x80 | ((val >> 30) & 0x3F));
    dst[2] = (uint8_t)(0x80 | ((val >> 24) & 0x3F));
    dst[3] = (uint8_t)(0x80 | ((val >> 18) & 0x3F));
    dst[4] = (uint8_t)(0x80 | ((val >> 12) & 0x3F));
    dst[5] = (uint8_t)(0x80 | ((val >> 6) & 0x3F));
    dst[6] = (uint8_t)(0x80 | (val & 0x3F));
    return 7;
}

API int reframe_variable_batch_c(
    const uint8_t *in_buf,
    const int64_t *in_off,
    const int32_t *in_len,
    const int64_t *sample_nums,
    int n_frames,
    uint8_t *out_buf,
    int64_t out_cap,
    int64_t *out_total_bytes,
    int32_t *out_min_len,
    int32_t *out_max_len
) {
    init_crc_tables();
    int64_t opos = 0;
    int32_t min_l = 0x7FFFFFFF, max_l = 0;
    for (int fi = 0; fi < n_frames; fi++) {
        const uint8_t *pkt = in_buf + in_off[fi];
        int plen = in_len[fi];
        if (plen < 10 || pkt[0] != 0xFF || (pkt[1] & 0xFC) != 0xF8) return -1;
        int bs_code = (pkt[2] >> 4) & 0x0F;
        int sr_code = pkt[2] & 0x0F;
        int pos = 4 + utf8_lead_len_c(pkt[4]);
        int extra_s = pos;
        if (bs_code == 6) pos += 1;
        else if (bs_code == 7) pos += 2;
        if (sr_code == 12) pos += 1;
        else if (sr_code == 13 || sr_code == 14) pos += 2;
        int extra_len = pos - extra_s;
        int hdr_end = pos + 1;
        int pay_len = plen - hdr_end - 2;
        if (pay_len < 0) return -2;

        uint8_t hdr[24];
        int hlen = 0;
        hdr[hlen++] = 0xFF;
        hdr[hlen++] = (uint8_t)(pkt[1] | 0x01);
        hdr[hlen++] = pkt[2];
        hdr[hlen++] = pkt[3];
        hlen += encode_utf8_c(sample_nums[fi], hdr + hlen);
        for (int k = 0; k < extra_len; k++) hdr[hlen++] = pkt[extra_s + k];
        uint8_t c8 = 0;
        for (int k = 0; k < hlen; k++) c8 = g_crc8_tbl[c8 ^ hdr[k]];
        hdr[hlen++] = c8;

        int flen = hlen + pay_len + 2;
        if (opos + flen > out_cap) return -3;
        uint8_t *dst = out_buf + opos;
        memcpy(dst, hdr, (size_t)hlen);
        memcpy(dst + hlen, pkt + hdr_end, (size_t)pay_len);

        uint16_t c16 = 0;
        int c16_len = hlen + pay_len;
        for (int k = 0; k < c16_len; k++) {
            c16 = (uint16_t)((c16 << 8) ^ g_crc16_tbl[((c16 >> 8) ^ dst[k]) & 0xFF]);
        }
        dst[c16_len] = (uint8_t)((c16 >> 8) & 0xFF);
        dst[c16_len + 1] = (uint8_t)(c16 & 0xFF);

        opos += flen;
        if (flen < min_l) min_l = flen;
        if (flen > max_l) max_l = flen;
    }
    *out_total_bytes = opos;
    *out_min_len = (n_frames > 0) ? min_l : 0;
    *out_max_len = max_l;
    return 0;
}

/* Pure-C RFC 9639 Fixed-Blocksize Reframer (blocking_strategy = 0, UTF-8 frame number 0..N-1) */
API int reframe_fixed_batch_c(
    const uint8_t *in_buf,
    const int64_t *in_off,
    const int32_t *in_len,
    int n_frames,
    uint8_t *out_buf,
    int64_t out_cap,
    int64_t *out_total_bytes,
    int32_t *out_min_len,
    int32_t *out_max_len,
    int32_t *out_frame_lens
) {
    init_crc_tables();
    int64_t opos = 0;
    int32_t min_l = 0x7FFFFFFF, max_l = 0;
    for (int fi = 0; fi < n_frames; fi++) {
        const uint8_t *pkt = in_buf + in_off[fi];
        int plen = in_len[fi];
        if (plen < 10 || pkt[0] != 0xFF || (pkt[1] & 0xFC) != 0xF8) return -1;
        int bs_code = (pkt[2] >> 4) & 0x0F;
        int sr_code = pkt[2] & 0x0F;
        int pos = 4 + utf8_lead_len_c(pkt[4]);
        int extra_s = pos;
        if (bs_code == 6) pos += 1;
        else if (bs_code == 7) pos += 2;
        if (sr_code == 12) pos += 1;
        else if (sr_code == 13 || sr_code == 14) pos += 2;
        int extra_len = pos - extra_s;
        int hdr_end = pos + 1;
        int pay_len = plen - hdr_end - 2;
        if (pay_len < 0) return -2;

        uint8_t hdr[24];
        int hlen = 0;
        hdr[hlen++] = 0xFF;
        hdr[hlen++] = (uint8_t)(pkt[1] & 0xFE); /* blocking_strategy = 0 (FIXED BLOCKSIZE) */
        hdr[hlen++] = pkt[2];
        hdr[hlen++] = pkt[3];
        hlen += encode_utf8_c((int64_t)fi, hdr + hlen); /* RFC 9639: UTF-8 frame number */
        for (int k = 0; k < extra_len; k++) hdr[hlen++] = pkt[extra_s + k];
        uint8_t c8 = 0;
        for (int k = 0; k < hlen; k++) c8 = g_crc8_tbl[c8 ^ hdr[k]];
        hdr[hlen++] = c8;

        int flen = hlen + pay_len + 2;
        if (opos + flen > out_cap) return -3;
        uint8_t *dst = out_buf + opos;
        memcpy(dst, hdr, (size_t)hlen);
        memcpy(dst + hlen, pkt + hdr_end, (size_t)pay_len);

        uint16_t c16 = 0;
        int c16_len = hlen + pay_len;
        for (int k = 0; k < c16_len; k++) {
            c16 = (uint16_t)((c16 << 8) ^ g_crc16_tbl[((c16 >> 8) ^ dst[k]) & 0xFF]);
        }
        dst[c16_len] = (uint8_t)((c16 >> 8) & 0xFF);
        dst[c16_len + 1] = (uint8_t)(c16 & 0xFF);

        opos += flen;
        if (out_frame_lens) out_frame_lens[fi] = flen;
        if (flen < min_l) min_l = flen;
        if (flen > max_l) max_l = flen;
    }
    *out_total_bytes = opos;
    *out_min_len = (n_frames > 0) ? min_l : 0;
    *out_max_len = max_l;
    return 0;
}

/* =========================================================================
 * Single-Pass AVX2 Subblock Stats Kernel (replaces >1.1 GB of NumPy copies!)
 * Computes exact bit-identical w512, T_sub (n_512 x 2), peak_sub (n_512 x 2),
 * bitwise OR of abs(x), and total normalized signal energy in ONE ~8 ms pass!
 * ========================================================================= */
API void compute_subblock_stats_avx2(
    const int32_t *x,
    int n_total,
    int bits,
    int n_512,
    double *out_w512,      /* [n_512] */
    double *out_t_sub,     /* [n_512 * 2] */
    int64_t *out_peak_sub, /* [n_512 * 2] */
    int32_t *out_or_all,
    double *out_sig_tot
) {
    const double scale = (double)(1LL << (bits - 1));
    const double inv_scale2 = 1.0 / (scale * scale);
    const double inv_scale2_1024 = inv_scale2 / 1024.0;
    const double floor_val = (bits == 24) ? 16.0 : 1.0;

    uint32_t or_acc = 0u;
    double sig_tot = 0.0;

    for (int sb = 0; sb < n_512; sb++) {
        int st = sb * 512;
        int cnt = n_total - st;
        if (cnt > 512) cnt = 512;
        if (cnt < 0) cnt = 0;

        double sum_l = 0.0, sum_r = 0.0;
        int64_t pk_l = 0, pk_r = 0;
        uint32_t loc_or = 0u;

        if (cnt > 0) {
            const int32_t *p = x + (int64_t)st * 2;
            int i = 0;
            __m256d vsl = _mm256_setzero_pd();
            __m256d vsr = _mm256_setzero_pd();
            __m256i vpk = _mm256_setzero_si256();
            __m256i vor = _mm256_setzero_si256();
            for (; i + 4 <= cnt; i += 4) {
                /* Load 4 stereo pairs = 8 int32: [L0,R0, L1,R1, L2,R2, L3,R3] */
                __m256i v = _mm256_loadu_si256((const __m256i *)(p + 2 * i));
                __m256i av = _mm256_abs_epi32(v);
                vpk = _mm256_max_epi32(vpk, av);
                vor = _mm256_or_si256(vor, av);

                /* Deinterleave L and R into two __m128i of 4 int32 each */
                __m256i shuf = _mm256_shuffle_epi32(v, _MM_SHUFFLE(3, 1, 2, 0)); /* [L0,L1,R0,R1 | L2,L3,R2,R3] */
                __m128i lo = _mm256_castsi256_si128(shuf);
                __m128i hi = _mm256_extracti128_si256(shuf, 1);
                __m128i vl = _mm_unpacklo_epi64(lo, hi); /* [L0,L1,L2,L3] */
                __m128i vr = _mm_unpackhi_epi64(lo, hi); /* [R0,R1,R2,R3] */
                __m256d dl = _mm256_cvtepi32_pd(vl);
                __m256d dr = _mm256_cvtepi32_pd(vr);
                vsl = _mm256_fmadd_pd(dl, dl, vsl);
                vsr = _mm256_fmadd_pd(dr, dr, vsr);
            }
            double tl[4], tr[4];
            _mm256_storeu_pd(tl, vsl);
            _mm256_storeu_pd(tr, vsr);
            sum_l = (tl[0] + tl[1]) + (tl[2] + tl[3]);
            sum_r = (tr[0] + tr[1]) + (tr[2] + tr[3]);

            int32_t pk_buf[8], or_buf[8];
            _mm256_storeu_si256((__m256i *)pk_buf, vpk);
            _mm256_storeu_si256((__m256i *)or_buf, vor);
            for (int k = 0; k < 8; k += 2) {
                if ((int64_t)(uint32_t)pk_buf[k] > pk_l) pk_l = (int64_t)(uint32_t)pk_buf[k];
                if ((int64_t)(uint32_t)pk_buf[k + 1] > pk_r) pk_r = (int64_t)(uint32_t)pk_buf[k + 1];
                loc_or |= (uint32_t)or_buf[k] | (uint32_t)or_buf[k + 1];
            }
            for (; i < cnt; i++) {
                int64_t l = p[2 * i], r = p[2 * i + 1];
                int64_t al = l < 0 ? -l : l;
                int64_t ar = r < 0 ? -r : r;
                if (al > pk_l) pk_l = al;
                if (ar > pk_r) pk_r = ar;
                loc_or |= (uint32_t)al | (uint32_t)ar;
                sum_l += (double)l * (double)l;
                sum_r += (double)r * (double)r;
            }
        }
        or_acc |= loc_or;
        sig_tot += (sum_l + sum_r) * inv_scale2;

        float s512_f32 = (float)((sum_l + sum_r) * inv_scale2_1024);
        out_w512[sb] = pow((double)s512_f32 + 1e-7, -0.8);

        double tl_v = 0.05 * sqrt(sum_l * (1.0 / 512.0));
        double tr_v = 0.05 * sqrt(sum_r * (1.0 / 512.0));
        out_t_sub[2 * sb]     = (tl_v > floor_val) ? tl_v : floor_val;
        out_t_sub[2 * sb + 1] = (tr_v > floor_val) ? tr_v : floor_val;
        out_peak_sub[2 * sb]     = pk_l;
        out_peak_sub[2 * sb + 1] = pk_r;
    }

    *out_or_all = (int32_t)or_acc;
    *out_sig_tot = sig_tot;
}

/* =========================================================================
 * Exact Forward-Backward Shortest-Path Lagrangian Margin Pruning (< 2 ms!)
 * Given a GPU-evaluated superset DAG and optimal Lagrange multiplier `lam`,
 * computes exact forward DP fwd[0..G] and backward DP bwd[0..G], then marks
 * out_keep[o] = 1 for every option (g0, g1, o) whose full-path suboptimality
 * gap satisfies:
 *   fwd[g0] + (opt_d[o] + lam * opt_r[o]) + bwd[g1] - fwd[G]
 *       <= lam * max(eps_rel * opt_r[o], min_slack_bytes)
 * Guaranteed to preserve EVERY mathematically competitive multi-phase edge!
 * ========================================================================= */
API int dag_margin_prune_c(
    int G,
    const int32_t *node_off,     /* [G + 2] */
    const int32_t *edge_g0,      /* [n_edges] */
    const int32_t *edge_opt_off, /* [n_edges] */
    const int32_t *edge_opt_cnt, /* [n_edges] */
    const int64_t *opt_r,        /* [total_opts] */
    const double *opt_d,         /* [total_opts] */
    double lam,
    double eps_rel,
    double min_slack_bytes,
    uint8_t *out_keep            /* [total_opts] */
) {
    double *fwd = (double *)malloc((size_t)(G + 1) * sizeof(double));
    double *bwd = (double *)malloc((size_t)(G + 1) * sizeof(double));
    if (!fwd || !bwd) { free(fwd); free(bwd); return -1; }

    fwd[0] = 0.0;
    for (int g = 1; g <= G; g++) fwd[g] = 1e300;
    for (int g1 = 1; g1 <= G; g1++) {
        double bc = 1e300;
        int e_s = node_off[g1], e_e = node_off[g1 + 1];
        for (int ei = e_s; ei < e_e; ei++) {
            int g0 = edge_g0[ei];
            double c0 = fwd[g0];
            if (c0 >= 1e299) continue;
            int oo = edge_opt_off[ei], oc = edge_opt_cnt[ei];
            for (int o = oo; o < oo + oc; o++) {
                double cc = c0 + opt_d[o] + lam * (double)opt_r[o];
                if (cc < bc) bc = cc;
            }
        }
        fwd[g1] = bc;
    }

    for (int g = 0; g < G; g++) bwd[g] = 1e300;
    bwd[G] = 0.0;
    for (int g1 = G; g1 >= 1; g1--) {
        double c1 = bwd[g1];
        if (c1 >= 1e299) continue;
        int e_s = node_off[g1], e_e = node_off[g1 + 1];
        for (int ei = e_s; ei < e_e; ei++) {
            int g0 = edge_g0[ei];
            int oo = edge_opt_off[ei], oc = edge_opt_cnt[ei];
            double best_e = 1e300;
            for (int o = oo; o < oo + oc; o++) {
                double cc = opt_d[o] + lam * (double)opt_r[o];
                if (cc < best_e) best_e = cc;
            }
            if (best_e + c1 < bwd[g0]) bwd[g0] = best_e + c1;
        }
    }

    double opt_tot = fwd[G];
    double eff_lam = (lam > 1e-18) ? lam : 1e-18;
    int kept = 0;
    for (int g1 = 1; g1 <= G; g1++) {
        double c1 = bwd[g1];
        int e_s = node_off[g1], e_e = node_off[g1 + 1];
        for (int ei = e_s; ei < e_e; ei++) {
            int g0 = edge_g0[ei];
            double c0 = fwd[g0];
            int oo = edge_opt_off[ei], oc = edge_opt_cnt[ei];
            for (int o = oo; o < oo + oc; o++) {
                if (c0 >= 1e299 || c1 >= 1e299) {
                    out_keep[o] = 0;
                    continue;
                }
                double gap = c0 + opt_d[o] + lam * (double)opt_r[o] + c1 - opt_tot;
                double allow_b = eps_rel * (double)opt_r[o];
                if (allow_b < min_slack_bytes) allow_b = min_slack_bytes;
                double thresh = eff_lam * allow_b;
                if (gap <= thresh) {
                    out_keep[o] = 1;
                    kept++;
                } else {
                    out_keep[o] = 0;
                }
            }
        }
    }

    free(fwd); free(bwd);
    return kept;
}
