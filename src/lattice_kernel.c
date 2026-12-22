/*
 * Native C fused kernel for flat integer-lattice rendering + 512-subblock MSE accumulation.
 * Exact IEEE-754 round-half-to-even (rint) parity with NumPy np.rint!
 */
#include <stdint.h>
#include <math.h>
#include <stdlib.h>

#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API
#endif

static inline int64_t rint_i64(double v) {
    /* rint uses default FE_TONEAREST (round-half-to-even), matching NumPy np.rint */
    return (int64_t)rint(v);
}

/*
 * Render N frames of F=2048 stereo int32 samples for per-frame candidate index k[f],
 * simultaneously accumulating 4x512 subblock MSE into mse_out[f*4 + sb],
 * and returning total M/S overflow fallback count via *ms_ov_out.
 *
 * a:       const int32_t [N * 2048 * 2]  (padded input PCM)
 * cap:     const int32_t [N]             (per-frame max shift)
 * k_in:    const int32_t [N]             (per-frame candidate index)
 * N:       number of 2048-sample frames
 * bits:    16 or 24
 * y_out:   int32_t [N * 2048 * 2]        (output PCM; may be NULL if only MSE is needed)
 * mse_out: double [N * 4]                (output 512-subblock MSE; may be NULL if only render is needed)
 * ms_ov_out: int32_t *                   (output M/S overflow fallback frame count)
 */
API void flatflac_render_and_mse(
    const int32_t *a,
    const int32_t *cap,
    const int32_t *k_in,
    int32_t N,
    int32_t bits,
    int32_t *y_out,
    double *mse_out,
    int32_t *ms_ov_out
) {
    const int64_t S = ((int64_t)1) << (bits - 1);
    const double inv_S = 1.0 / (double)S;
    const double inv_S2_1024 = (inv_S * inv_S) / 1024.0; /* 512 samples * 2 channels */
    int32_t ms_ov = 0;

    int32_t tmp_l[2048];
    int32_t tmp_r[2048];

    for (int32_t f = 0; f < N; ++f) {
        int32_t k = k_in[f];
        int32_t max_k = 2 * cap[f];
        if (k > max_k) k = max_k;
        if (k < 0) k = 0;

        const int32_t *af = a + ((size_t)f * 2048u * 2u);
        int32_t *yf = y_out ? (y_out + ((size_t)f * 2048u * 2u)) : NULL;

        if (k == 0) {
            if (yf) {
                for (int i = 0; i < 4096; ++i) yf[i] = af[i];
            }
            if (mse_out) {
                mse_out[f * 4 + 0] = 0.0;
                mse_out[f * 4 + 1] = 0.0;
                mse_out[f * 4 + 2] = 0.0;
                mse_out[f * 4 + 3] = 0.0;
            }
            continue;
        }

        const int32_t s = k >> 1;
        const int64_t q = ((int64_t)1) << s;
        const double inv_q = 1.0 / (double)q;
        const int64_t lim = ((S - 1) / q) * q;

        int use_ms = (k & 1);
        if (use_ms) {
            const double inv_2q = 0.5 * inv_q;
            int bad = 0;
            for (int i = 0; i < 2048; ++i) {
                int64_t l = (int64_t)af[2 * i];
                int64_t r = (int64_t)af[2 * i + 1];
                int64_t mid = rint_i64((double)(l + r) * inv_2q) * q;
                int64_t side = rint_i64((double)(l - r) * inv_2q) * q;
                int64_t left = mid + side;
                int64_t right = mid - side;
                if (left >= S || left <= -S || right >= S || right <= -S) {
                    bad = 1;
                    break;
                }
                tmp_l[i] = (int32_t)left;
                tmp_r[i] = (int32_t)right;
            }
            if (!bad) {
                if (yf) {
                    for (int i = 0; i < 2048; ++i) {
                        yf[2 * i] = tmp_l[i];
                        yf[2 * i + 1] = tmp_r[i];
                    }
                }
                if (mse_out) {
                    for (int sb = 0; sb < 4; ++sb) {
                        double acc = 0.0;
                        int base = sb * 512;
                        for (int i = 0; i < 512; ++i) {
                            int idx = base + i;
                            double dl = (double)tmp_l[idx] - (double)af[2 * idx];
                            double dr = (double)tmp_r[idx] - (double)af[2 * idx + 1];
                            acc += dl * dl + dr * dr;
                        }
                        mse_out[f * 4 + sb] = acc * inv_S2_1024;
                    }
                }
                continue;
            } else {
                ms_ov += 1;
                /* fall through to L/R quantization */
            }
        }

        /* L/R flat quantization */
        for (int sb = 0; sb < 4; ++sb) {
            double acc = 0.0;
            int base = sb * 512;
            for (int i = 0; i < 512; ++i) {
                int idx = base + i;
                int64_t l = (int64_t)af[2 * idx];
                int64_t r = (int64_t)af[2 * idx + 1];
                int64_t ql = rint_i64((double)l * inv_q) * q;
                int64_t qr = rint_i64((double)r * inv_q) * q;
                if (ql > lim) ql = lim;
                else if (ql < -lim) ql = -lim;
                if (qr > lim) qr = lim;
                else if (qr < -lim) qr = -lim;
                if (yf) {
                    yf[2 * idx] = (int32_t)ql;
                    yf[2 * idx + 1] = (int32_t)qr;
                }
                if (mse_out) {
                    double dl = (double)(ql - l);
                    double dr = (double)(qr - r);
                    acc += dl * dl + dr * dr;
                }
            }
            if (mse_out) {
                mse_out[f * 4 + sb] = acc * inv_S2_1024;
            }
        }
    }

    if (ms_ov_out) *ms_ov_out = ms_ov;
}

/*
 * Fast C computation of per-frame cap and per-512-subblock sig = mean(rms^2)
 * without allocating any (N, 4, 512, 2) float64 arrays in Python.
 */
API void flatflac_setup_stats(
    const int32_t *a,
    int32_t N,
    int32_t bits,
    int32_t *cap_out,
    double *sig_out
) {
    const int64_t S = ((int64_t)1) << (bits - 1);
    const double inv_S = 1.0 / (double)S;
    const double inv_S2_512 = (inv_S * inv_S) / 512.0;
    const double floor_val = (bits == 24) ? (16.0 * inv_S) : (1.0 * inv_S);
    const int32_t max_s = bits - 6;

    for (int32_t f = 0; f < N; ++f) {
        const int32_t *af = a + ((size_t)f * 2048u * 2u);
        double cmin = 1e30;
        for (int sb = 0; sb < 4; ++sb) {
            double sl = 0.0, sr = 0.0;
            int base = sb * 512;
            for (int i = 0; i < 512; ++i) {
                int idx = base + i;
                double l = (double)af[2 * idx];
                double r = (double)af[2 * idx + 1];
                sl += l * l;
                sr += r * r;
            }
            double p_l = sl * inv_S2_512;
            double p_r = sr * inv_S2_512;
            sig_out[f * 4 + sb] = 0.5 * (p_l + p_r);
            double cl = sqrt(p_l) * 0.05;
            double cr = sqrt(p_r) * 0.05;
            if (cl < floor_val) cl = floor_val;
            if (cr < floor_val) cr = floor_val;
            if (cl < cmin) cmin = cl;
            if (cr < cmin) cmin = cr;
        }
        double arg = cmin * (2.0 * (double)S);
        if (arg < 1.0) arg = 1.0;
        int32_t c = (int32_t)floor(log2(arg));
        if (c < 0) c = 0;
        if (c > max_s) c = max_s;
        cap_out[f] = c;
    }
}
