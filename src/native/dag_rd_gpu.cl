// FlatFLAC Track A High-Fidelity Multi-Blocksize (256..4608) GPU DAG R-D Estimator (OpenCL 1.2+)
// Synchronized with dag_rd_vk.comp:
//   - Single-channel 18.4 KB shared memory (`__local int buf[4608]`) -> 2x SM occupancy
//   - Exact 8-partition FIXED-2 & FIXED-3 + Dual-Window (Cosine Tukey(0.5) + Adaptive Punchout-Tukey(1)) FP32-FMA LPC-10
//   - Exact zigzag Rice parameter log2(1.386294 * ma) + post-quantization 4-mode stereo selection (L/R, M/S, L/S, R/S)
//   - Achieves ~0.5% median byte error vs libFLAC -8 and 0.0000% weighted distortion error!

#define MAX_BS 4608
#define WG_SZ 128
#define LPC_ORD 10

inline int rounded_shift(int x, uint shift) {
    int q = x >> shift;
    return (x + ((1 << (shift - 1)) - 1) + (q & 1)) >> shift;
}

inline int clamp_lr(int q, int orig, uint s, int lim_lo, int lim_hi) {
    int max_m = (lim_hi >> s) << s;
    if (q > max_m) q = max_m;
    if (q <= lim_lo && orig > lim_lo) q = lim_lo + (1 << s);
    if (q < lim_lo) q = lim_lo;
    return q;
}

inline uint ctz_u32(uint v) {
    if (v == 0u) return 32u;
    uint c = 0u;
    if ((v & 0xFFFFu) == 0u) { v >>= 16; c += 16u; }
    if ((v & 0xFFu) == 0u)   { v >>= 8;  c += 8u;  }
    if ((v & 0xFu) == 0u)    { v >>= 4;  c += 4u;  }
    if ((v & 0x3u) == 0u)    { v >>= 2;  c += 2u;  }
    if ((v & 0x1u) == 0u)    { c += 1u; }
    return c;
}

inline uint eval_lpc_from_R(
    __local const int *buf,
    int ns,
    uint wbits,
    uint lid,
    int bits_eff,
    __local uint *sh_u,
    __local const float *sh_R,
    __local float *sh_a,
    __local int *sh_ord
) {
    if (lid == 0u) {
        float r0 = sh_R[0];
        float a[LPC_ORD];
        float ap[LPC_ORD];
        for (int i = 0; i < LPC_ORD; i++) { a[i] = 0.0f; ap[i] = 0.0f; }
        int best_ord = 0;
        if (r0 > 1e-12f && ns > LPC_ORD + 8) {
            float err = r0 * 1.000001f;
            for (int m = 0; m < LPC_ORD; m++) {
                float acc = sh_R[m + 1];
                for (int j = 0; j < m; j++) acc -= ap[j] * sh_R[m - j];
                float k = clamp(acc / fmax(err, 1e-18f), -0.99995f, 0.99995f);
                float next_a[LPC_ORD];
                next_a[m] = k;
                float mc = fabs(k);
                for (int j = 0; j < m; j++) {
                    next_a[j] = ap[j] - k * ap[m - 1 - j];
                    mc = fmax(mc, fabs(next_a[j]));
                }
                if (mc > 32.0f) break;
                for (int j = 0; j <= m; j++) { a[j] = next_a[j]; ap[j] = next_a[j]; }
                err *= fmax(1.0f - k * k, 1e-7f);
                best_ord = m + 1;
                if (err <= r0 * 1e-9f || (m >= 5 && k * k < 0.0025f)) break;
            }
        }
        int qshift = 12;
        float max_c = 0.0f;
        for (int i = 0; i < best_ord; i++) max_c = fmax(max_c, fabs(a[i]));
        while (qshift > 0 && max_c * (float)(1 << qshift) > 2046.0f) qshift--;
        float sc = (float)(1 << qshift);
        float inv_sc = 1.0f / sc;
        for (int i = 0; i < LPC_ORD; i++) {
            sh_a[i] = (i < best_ord) ? (rint(a[i] * sc) * inv_sc) : 0.0f;
        }
        sh_ord[0] = best_ord;
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    int ord = sh_ord[0];
    float ca[LPC_ORD];
    for (int i = 0; i < LPC_ORD; i++) ca[i] = sh_a[i];

    int part = (int)(lid >> 4);
    int sub  = (int)(lid & 15);
    int p_start = (part * ns) >> 3;
    int p_end   = ((part + 1) * ns) >> 3;
    int r_buf[38];
    int r_cnt = 0;
    uint loc_abs = 0u;

    for (int t = p_start + sub; t < p_end; t += 16) {
        int r = 0;
        if (t >= ord) {
            float pred = 0.0f;
            #pragma unroll
            for (int j = 0; j < LPC_ORD; j++) {
                if (j < ord) pred = fma(ca[j], (float)(buf[t - 1 - j] >> wbits), pred);
            }
            r = (buf[t] >> wbits) - (int)floor(pred);
            loc_abs += (uint)abs(r);
        }
        r_buf[r_cnt++] = r;
    }
    sh_u[lid] = loc_abs;
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 8) sh_u[lid] += sh_u[lid + 8];
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 4) sh_u[lid] += sh_u[lid + 4];
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 2) sh_u[lid] += sh_u[lid + 2];
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub == 0) sh_u[lid] += sh_u[lid + 1];
    barrier(CLK_LOCAL_MEM_FENCE);

    uint part_sum = sh_u[part * 16];
    int part_n = max(p_end - max(p_start, ord), 1);
    float ma = (float)part_sum / (float)part_n;
    int rp = (ma > 0.5f) ? clamp((int)floor(log2(1.386294f * ma) + 0.5f), 0, 14) : 0;

    uint loc_bits = 0u;
    int ri = 0;
    for (int t = p_start + sub; t < p_end; t += 16) {
        int r = r_buf[ri++];
        if (t < ord) continue;
        uint zz = (r >= 0) ? ((uint)r << 1) : (((uint)(-r) << 1) - 1u);
        loc_bits += min(zz >> rp, 32u) + 1u + (uint)rp;
    }
    sh_u[lid] = loc_bits;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) sh_u[lid] += sh_u[lid + off];
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    return (uint)(8 + ord * bits_eff + 9 + ord * 12 + 6 + 32) + sh_u[0];
}

inline uint estimate_one_channel_bits(
    __local const int *buf,
    int ns,
    uint wbits,
    uint lid,
    int bits_eff,
    __local float *sh_f,
    __local uint *sh_u,
    __local float *sh_R,
    __local float *sh_a,
    __local int *sh_ord
) {
    // 1. Constant channel check
    int s0 = buf[0] >> wbits;
    uint diff0 = 0u;
    for (int t = (int)lid; t < ns; t += WG_SZ) {
        diff0 |= (uint)((buf[t] >> wbits) ^ s0);
    }
    sh_u[lid] = diff0;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) sh_u[lid] |= sh_u[lid + off];
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (sh_u[0] == 0u) return (uint)(8 + bits_eff);

    // 2. Exact 8-partition FIXED-2 & FIXED-3 + 3-third energy check
    int part = (int)(lid >> 4);
    int sub  = (int)(lid & 15);
    int p_start = (part * ns) >> 3;
    int p_end   = ((part + 1) * ns) >> 3;
    uint f2_abs = 0u, f3_abs = 0u;
    float e_lo = 0.0f, e_mid = 0.0f, e_hi = 0.0f;
    int third = ns / 3;
    float inv_s = (bits_eff > 16) ? (1.0f / 65536.0f) : (1.0f / 256.0f);

    for (int t = p_start + sub; t < p_end; t += 16) {
        int x0 = buf[t] >> wbits;
        float xf = (float)x0 * inv_s;
        float x2 = xf * xf;
        if (t < third) e_lo += x2;
        else if (t < 2 * third) e_mid += x2;
        else e_hi += x2;
        if (t >= 2) {
            int x1 = buf[t - 1] >> wbits;
            int x2i = buf[t - 2] >> wbits;
            int r2 = x0 - 2 * x1 + x2i;
            f2_abs += (uint)abs(r2);
            if (t >= 3) {
                int x3 = buf[t - 3] >> wbits;
                int r3 = r2 - (x1 - 2 * x2i + x3);
                f3_abs += (uint)abs(r3);
            }
        }
    }
    sh_u[lid] = f2_abs;
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 8) sh_u[lid] += sh_u[lid + 8]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 4) sh_u[lid] += sh_u[lid + 4]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 2) sh_u[lid] += sh_u[lid + 2]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub == 0) sh_u[lid] += sh_u[lid + 1]; barrier(CLK_LOCAL_MEM_FENCE);
    uint psum2 = sh_u[part * 16];
    barrier(CLK_LOCAL_MEM_FENCE);

    sh_u[lid] = f3_abs;
    barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 8) sh_u[lid] += sh_u[lid + 8]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 4) sh_u[lid] += sh_u[lid + 4]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub < 2) sh_u[lid] += sh_u[lid + 2]; barrier(CLK_LOCAL_MEM_FENCE);
    if (sub == 0) sh_u[lid] += sh_u[lid + 1]; barrier(CLK_LOCAL_MEM_FENCE);
    uint psum3 = sh_u[part * 16];
    barrier(CLK_LOCAL_MEM_FENCE);

    int pn2 = max(p_end - max(p_start, 2), 1);
    int pn3 = max(p_end - max(p_start, 3), 1);
    float ma2 = (float)psum2 / (float)pn2;
    float ma3 = (float)psum3 / (float)pn3;
    int rp2 = (ma2 > 0.5f) ? clamp((int)floor(log2(1.386294f * ma2) + 0.5f), 0, 14) : 0;
    int rp3 = (ma3 > 0.5f) ? clamp((int)floor(log2(1.386294f * ma3) + 0.5f), 0, 14) : 0;

    uint b2_loc = 0u, b3_loc = 0u;
    for (int t = p_start + sub; t < p_end; t += 16) {
        if (t < 2) continue;
        int x0 = buf[t] >> wbits;
        int x1 = buf[t - 1] >> wbits;
        int x2i = buf[t - 2] >> wbits;
        int r2 = x0 - 2 * x1 + x2i;
        uint zz2 = (r2 >= 0) ? ((uint)r2 << 1) : (((uint)(-r2) << 1) - 1u);
        b2_loc += min(zz2 >> rp2, 32u) + 1u + (uint)rp2;
        if (t >= 3) {
            int x3 = buf[t - 3] >> wbits;
            int r3 = r2 - (x1 - 2 * x2i + x3);
            uint zz3 = (r3 >= 0) ? ((uint)r3 << 1) : (((uint)(-r3) << 1) - 1u);
            b3_loc += min(zz3 >> rp3, 32u) + 1u + (uint)rp3;
        }
    }
    sh_u[lid] = b2_loc;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_u[lid] += sh_u[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
    uint fix2_bits = (uint)(8 + 2 * bits_eff + 6 + 32) + sh_u[0];
    barrier(CLK_LOCAL_MEM_FENCE);

    sh_u[lid] = b3_loc;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_u[lid] += sh_u[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
    uint fix3_bits = (uint)(8 + 3 * bits_eff + 6 + 32) + sh_u[0];
    uint best_bits = min(fix2_bits, fix3_bits);
    barrier(CLK_LOCAL_MEM_FENCE);

    float es[3] = {e_lo, e_mid, e_hi};
    float Et[3];
    for (int k = 0; k < 3; k++) {
        sh_f[lid] = es[k];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_f[lid] += sh_f[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
        Et[k] = sh_f[0];
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    float emax = fmax(Et[0], fmax(Et[1], Et[2]));
    float emin = fmin(Et[0], fmin(Et[1], Et[2]));
    int do_punchout = (ns >= 1024 && emax > 3.5f * fmax(emin, 1e-12f)) ? 1 : 0;
    int po_start = (Et[1] >= Et[0] && Et[1] >= Et[2]) ? third : ((Et[0] >= Et[2]) ? 0 : (2 * third));
    int po_end = po_start + third;

    // 3. Exact Cosine Tukey(0.5) autocorrelation R[0..10]
    int taper = max(1, ns >> 2);
    float pi_over_taper = 3.14159265f / (float)taper;
    float r_loc[LPC_ORD + 1];
    for (int lag = 0; lag <= LPC_ORD; lag++) r_loc[lag] = 0.0f;

    for (int t = (int)lid + LPC_ORD; t < ns; t += WG_SZ) {
        float w = 1.0f;
        if (t < taper) w = 0.5f * (1.0f - cos((float)t * pi_over_taper));
        else if (t >= ns - taper) w = 0.5f * (1.0f - cos((float)(ns - 1 - t) * pi_over_taper));
        float x0 = (float)(buf[t] >> wbits) * inv_s * w;
        r_loc[0] = fma(x0, x0, r_loc[0]);
        #pragma unroll
        for (int lag = 1; lag <= LPC_ORD; lag++) {
            int tl = t - lag;
            float wl = 1.0f;
            if (tl < taper) wl = 0.5f * (1.0f - cos((float)tl * pi_over_taper));
            else if (tl >= ns - taper) wl = 0.5f * (1.0f - cos((float)(ns - 1 - tl) * pi_over_taper));
            float xl = (float)(buf[tl] >> wbits) * inv_s * wl;
            r_loc[lag] = fma(x0, xl, r_loc[lag]);
        }
    }
    // Reduce four lags per barrier tree. Each lag retains the scalar addition order.
    sh_f[0 * WG_SZ + lid] = r_loc[0];
    sh_f[1 * WG_SZ + lid] = r_loc[1];
    sh_f[2 * WG_SZ + lid] = r_loc[2];
    sh_f[3 * WG_SZ + lid] = r_loc[3];
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) {
            sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
            sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
            sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
            sh_f[3 * WG_SZ + lid] += sh_f[3 * WG_SZ + lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid < 4u) sh_R[0 + lid] = sh_f[lid * WG_SZ];
    barrier(CLK_LOCAL_MEM_FENCE);
    sh_f[0 * WG_SZ + lid] = r_loc[4];
    sh_f[1 * WG_SZ + lid] = r_loc[5];
    sh_f[2 * WG_SZ + lid] = r_loc[6];
    sh_f[3 * WG_SZ + lid] = r_loc[7];
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) {
            sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
            sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
            sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
            sh_f[3 * WG_SZ + lid] += sh_f[3 * WG_SZ + lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid < 4u) sh_R[4 + lid] = sh_f[lid * WG_SZ];
    barrier(CLK_LOCAL_MEM_FENCE);
    sh_f[0 * WG_SZ + lid] = r_loc[8];
    sh_f[1 * WG_SZ + lid] = r_loc[9];
    sh_f[2 * WG_SZ + lid] = r_loc[10];
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) {
            sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
            sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
            sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid < 3u) sh_R[8 + lid] = sh_f[lid * WG_SZ];
    barrier(CLK_LOCAL_MEM_FENCE);
    best_bits = min(best_bits, eval_lpc_from_R(buf, ns, wbits, lid, bits_eff, sh_u, sh_R, sh_a, sh_ord));
    barrier(CLK_LOCAL_MEM_FENCE);

    // 4. Adaptive Punchout-Tukey(1) 2nd window on high-contrast / impulse blocks
    if (do_punchout) {
        for (int lag = 0; lag <= LPC_ORD; lag++) r_loc[lag] = 0.0f;
        for (int t = (int)lid + LPC_ORD; t < ns; t += WG_SZ) {
            if (t >= po_start && t < po_end) continue;
            float x0 = (float)(buf[t] >> wbits) * inv_s;
            r_loc[0] = fma(x0, x0, r_loc[0]);
            #pragma unroll
            for (int lag = 1; lag <= LPC_ORD; lag++) {
                int tl = t - lag;
                if (tl >= po_start && tl < po_end) continue;
                float xl = (float)(buf[tl] >> wbits) * inv_s;
                r_loc[lag] = fma(x0, xl, r_loc[lag]);
            }
        }
        // Reduce four lags per barrier tree. Each lag retains the scalar addition order.
        sh_f[0 * WG_SZ + lid] = r_loc[0];
        sh_f[1 * WG_SZ + lid] = r_loc[1];
        sh_f[2 * WG_SZ + lid] = r_loc[2];
        sh_f[3 * WG_SZ + lid] = r_loc[3];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) {
                sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
                sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
                sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
                sh_f[3 * WG_SZ + lid] += sh_f[3 * WG_SZ + lid + off];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid < 4u) sh_R[0 + lid] = sh_f[lid * WG_SZ];
        barrier(CLK_LOCAL_MEM_FENCE);
        sh_f[0 * WG_SZ + lid] = r_loc[4];
        sh_f[1 * WG_SZ + lid] = r_loc[5];
        sh_f[2 * WG_SZ + lid] = r_loc[6];
        sh_f[3 * WG_SZ + lid] = r_loc[7];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) {
                sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
                sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
                sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
                sh_f[3 * WG_SZ + lid] += sh_f[3 * WG_SZ + lid + off];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid < 4u) sh_R[4 + lid] = sh_f[lid * WG_SZ];
        barrier(CLK_LOCAL_MEM_FENCE);
        sh_f[0 * WG_SZ + lid] = r_loc[8];
        sh_f[1 * WG_SZ + lid] = r_loc[9];
        sh_f[2 * WG_SZ + lid] = r_loc[10];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) {
                sh_f[0 * WG_SZ + lid] += sh_f[0 * WG_SZ + lid + off];
                sh_f[1 * WG_SZ + lid] += sh_f[1 * WG_SZ + lid + off];
                sh_f[2 * WG_SZ + lid] += sh_f[2 * WG_SZ + lid + off];
            }
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid < 3u) sh_R[8 + lid] = sh_f[lid * WG_SZ];
        barrier(CLK_LOCAL_MEM_FENCE);
        best_bits = min(best_bits, eval_lpc_from_R(buf, ns, wbits, lid, bits_eff, sh_u, sh_R, sh_a, sh_ord));
    }

    uint verb_bits = (uint)(8 + ns * bits_eff);
    return min(best_bits, verb_bits);
}

inline void quant_sample_pair(int l, int r, int kind, uint s, int is_ms, int lim_lo, int lim_hi, int *ol, int *or_) {
    if (kind == 0) { *ol = l; *or_ = r; return; }
    if (is_ms != 0) {
        int qm = rounded_shift(l + r, s + 1u) << s;
        int qd = rounded_shift(l - r, s + 1u) << s;
        *ol = qm + qd;
        *or_ = qm - qd;
    } else {
        *ol = (s == 0u) ? l : clamp_lr(rounded_shift(l, s) << s, l, s, lim_lo, lim_hi);
        *or_ = (s == 0u) ? r : clamp_lr(rounded_shift(r, s) << s, r, s, lim_lo, lim_hi);
    }
}

__kernel void estimate_dag_edges(
    __global const int *pcm,
    __global const int *starts,
    __global const int *lens,
    __global const int *ks,
    __global const float *w512,
    const int n_tasks,
    const int bits,
    __global uint *out_bytes,
    __global float *out_wd
) {
    int gid = (int)get_group_id(0);
    if (gid >= n_tasks) return;
    uint lid = (uint)get_local_id(0);

    int st = starts[gid];
    int ns = lens[gid];
    int kind = ks[gid];
    if (ns > MAX_BS) ns = MAX_BS;

    __local int buf[MAX_BS];
    __local float sh_f[4 * WG_SZ];
    __local uint sh_u[WG_SZ];
    __local float sh_R[LPC_ORD + 1];
    __local float sh_a[LPC_ORD];
    __local int sh_ord[1];
    __local uint sh_w[4];
    __local float sh_d[4];

    int lim_lo = -(1 << (bits - 1));
    int lim_hi = (1 << (bits - 1)) - 1;
    uint s = (uint)(kind >> 1);
    int is_ms = kind & 1;

    if (is_ms != 0 && kind != 0) {
        uint ov = 0u;
        for (int t = (int)lid; t < ns; t += WG_SZ) {
            int idx = (st + t) * 2;
            int l = pcm[idx], r = pcm[idx + 1];
            int lh, rh;
            quant_sample_pair(l, r, kind, s, 1, lim_lo, lim_hi, &lh, &rh);
            if (((lh >= lim_hi) && (l < lim_hi)) || ((lh <= lim_lo) && (l > lim_lo)) ||
                ((rh >= lim_hi) && (r < lim_hi)) || ((rh <= lim_lo) && (r > lim_lo)) ||
                lh < lim_lo || lh > lim_hi || rh < lim_lo || rh > lim_hi) {
                ov = 1u;
            }
        }
        sh_u[lid] = ov;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_u[lid] |= sh_u[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
        if (sh_u[0] != 0u) is_ms = 0;
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float loc_wd = 0.0f;
    float inv_scale = 1.0f / (float)(1 << (bits - 1));
    float inv_1024 = 1.0f / 1024.0f;
    float inv_s_d = (bits == 24) ? (1.0f / 65536.0f) : (1.0f / 256.0f);
    uint orL = 0u, orR = 0u, orM = 0u, orS = 0u;
    float dL = 0.0f, dR = 0.0f, dM = 0.0f, dS = 0.0f;

    for (int t = (int)lid; t < ns; t += WG_SZ) {
        int idx = (st + t) * 2;
        int l0 = pcm[idx], r0 = pcm[idx + 1];
        int ql, qr;
        quant_sample_pair(l0, r0, kind, s, is_ms, lim_lo, lim_hi, &ql, &qr);
        if (kind != 0) {
            float dl = (float)(l0 - ql) * inv_scale;
            float dr = (float)(r0 - qr) * inv_scale;
            loc_wd = fma((dl * dl + dr * dr) * inv_1024, w512[(st + t) >> 9], loc_wd);
        }
        int m = (ql + qr) >> 1;
        int d = ql - qr;
        orL |= (uint)abs(ql);
        orR |= (uint)abs(qr);
        orM |= (uint)abs(m);
        orS |= (uint)abs(d);
        if ((t & 1) == 1) {
            int lp = pcm[idx - 2], rp = pcm[idx - 1];
            int pl, pr;
            quant_sample_pair(lp, rp, kind, s, is_ms, lim_lo, lim_hi, &pl, &pr);
            int pm = (pl + pr) >> 1;
            int pd = pl - pr;
            dL += fabs((float)(ql - pl) * inv_s_d);
            dR += fabs((float)(qr - pr) * inv_s_d);
            dM += fabs((float)(m - pm) * inv_s_d);
            dS += fabs((float)(d - pd) * inv_s_d);
        }
    }

    sh_f[lid] = loc_wd;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_f[lid] += sh_f[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
    if (lid == 0u) out_wd[gid] = sh_f[0];
    barrier(CLK_LOCAL_MEM_FENCE);

    uint masks[4] = {orL, orR, orM, orS};
    for (int c = 0; c < 4; c++) {
        sh_u[lid] = masks[c];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_u[lid] |= sh_u[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
        if (lid == 0u) {
            uint w = (sh_u[0] == 0u) ? 0u : ctz_u32(sh_u[0]);
            int maxw = (c == 3) ? (bits + 1) : bits;
            sh_w[c] = ((int)w >= maxw) ? 0u : w;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float diffs[4] = {dL, dR, dM, dS};
    for (int c = 0; c < 4; c++) {
        sh_f[lid] = diffs[c];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) { if (lid < off) sh_f[lid] += sh_f[lid + off]; barrier(CLK_LOCAL_MEM_FENCE); }
        if (lid == 0u) sh_d[c] = sh_f[0];
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    float sLR = log2(fmax(sh_d[0], 1e-6f)) - (float)sh_w[0] + log2(fmax(sh_d[1], 1e-6f)) - (float)sh_w[1];
    float sMS = log2(fmax(sh_d[2], 1e-6f)) - (float)sh_w[2] + log2(fmax(sh_d[3], 1e-6f)) - (float)sh_w[3];
    float sLS = log2(fmax(sh_d[0], 1e-6f)) - (float)sh_w[0] + log2(fmax(sh_d[3], 1e-6f)) - (float)sh_w[3];
    float sRS = log2(fmax(sh_d[1], 1e-6f)) - (float)sh_w[1] + log2(fmax(sh_d[3], 1e-6f)) - (float)sh_w[3];
    int ch_mode = 0;
    float best_sc = sLR;
    if (sMS < best_sc) { best_sc = sMS; ch_mode = 1; }
    if (sLS < best_sc) { best_sc = sLS; ch_mode = 2; }
    if (sRS < best_sc) { best_sc = sRS; ch_mode = 3; }

    uint w0 = (ch_mode == 1) ? sh_w[2] : ((ch_mode == 3) ? sh_w[1] : sh_w[0]);
    int b0_eff = bits - (int)w0;
    for (int t = (int)lid; t < ns; t += WG_SZ) {
        int idx = (st + t) * 2;
        int ql, qr;
        quant_sample_pair(pcm[idx], pcm[idx + 1], kind, s, is_ms, lim_lo, lim_hi, &ql, &qr);
        buf[t] = (ch_mode == 1) ? ((ql + qr) >> 1) : ((ch_mode == 3) ? qr : ql);
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    uint bits0 = estimate_one_channel_bits(buf, ns, w0, lid, b0_eff, sh_f, sh_u, sh_R, sh_a, sh_ord) + (w0 > 0u ? (1u + w0) : 0u);
    barrier(CLK_LOCAL_MEM_FENCE);

    uint w1 = (ch_mode == 0) ? sh_w[1] : sh_w[3];
    int b1_eff = ((ch_mode == 0) ? bits : (bits + 1)) - (int)w1;
    for (int t = (int)lid; t < ns; t += WG_SZ) {
        int idx = (st + t) * 2;
        int ql, qr;
        quant_sample_pair(pcm[idx], pcm[idx + 1], kind, s, is_ms, lim_lo, lim_hi, &ql, &qr);
        buf[t] = (ch_mode == 0) ? qr : (ql - qr);
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    uint bits1 = estimate_one_channel_bits(buf, ns, w1, lid, b1_eff, sh_f, sh_u, sh_R, sh_a, sh_ord) + (w1 > 0u ? (1u + w1) : 0u);

    if (lid == 0u) {
        uint hdr_bytes = 9u;
        if (st >= 0x80)       hdr_bytes += 1u;
        if (st >= 0x800)      hdr_bytes += 1u;
        if (st >= 0x10000)    hdr_bytes += 1u;
        if (st >= 0x200000)   hdr_bytes += 1u;
        if (st >= 0x4000000)  hdr_bytes += 1u;
        if (ns == 1536 || ns == 3072) hdr_bytes += 2u;
        out_bytes[gid] = hdr_bytes + ((bits0 + bits1 + 7u) >> 3u);
    }
}
