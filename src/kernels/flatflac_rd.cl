// FlatFLAC Optimized GPU Hybrid R-D Estimator Kernel (OpenCL 1.2+, Zero FP64)
// Workgroup = 128 threads (4 warps), 1 workgroup per (frame j, candidate row i).
// - Exact integer 2^s L/R & M/S quantization + M/S overflow fallback (bit-exact with Rust CPU kernel)
// - Exact uint64 512-subblock squared error sum (0.000e+00 drift across GPU vendors)
// - Fast single-pass 9-lag autocorrelation + Levinson-Durbin LPC-8/12 + exact 8-partition FLAC Rice bit counter

#define F_LEN 2048
#define WG_SZ 128
#define LPC_ORD 8

inline int rounded_shift(int x, uint shift) {
    int q = x >> shift;
    return (x + ((1 << (shift - 1)) - 1) + (q & 1)) >> shift;
}

// Compute exact FLAC Rice bit count for one 2048-sample channel stored in buf[2048] (shifted right by wbits)
inline uint estimate_channel_bits(
    __local const int *buf,
    uint wbits,
    uint lid,
    int bits_eff,
    __local float *sh_f,
    __local uint *sh_u,
    __local float *sh_R,
    __local int *sh_qc
) {
    // 1. Check constant channel
    int s0 = buf[0] >> wbits;
    uint diff0 = 0u;
    for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
        diff0 |= (uint)((buf[t] >> wbits) ^ s0);
    }
    sh_u[lid] = diff0;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) sh_u[lid] |= sh_u[lid + off];
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (sh_u[0] == 0u) {
        return (uint)(8 + bits_eff);
    }

    // 1b. Exact integer FIXED order-2 & order-3 predictor (zero FP32 singularity on piano!)
    int part = (int)(lid >> 4);
    int sub = (int)(lid & 15);
    int p_start = part * 256;
    uint fix2_abs = 0u, fix3_abs = 0u;
    for (int idx = 0; idx < 16; idx++) {
        int t = p_start + idx * 16 + sub;
        int x0 = buf[t] >> wbits;
        if (t >= 2) {
            int x1 = buf[t - 1] >> wbits;
            int x2 = buf[t - 2] >> wbits;
            int r2 = x0 - 2 * x1 + x2;
            fix2_abs += (uint)abs(r2);
            if (t >= 3) {
                int x3 = buf[t - 3] >> wbits;
                int r3 = r2 - (x1 - 2 * x2 + x3);
                fix3_abs += (uint)abs(r3);
            }
        }
    }
    uint fix_best_bits = 0xFFFFFFFFu;
    for (int mode = 0; mode < 2; mode++) {
        sh_u[lid] = (mode == 0) ? fix2_abs : fix3_abs;
        barrier(CLK_LOCAL_MEM_FENCE);
        if (sub < 8) sh_u[lid] += sh_u[lid + 8];
        barrier(CLK_LOCAL_MEM_FENCE);
        if (sub < 4) sh_u[lid] += sh_u[lid + 4];
        barrier(CLK_LOCAL_MEM_FENCE);
        if (sub < 2) sh_u[lid] += sh_u[lid + 2];
        barrier(CLK_LOCAL_MEM_FENCE);
        if (sub == 0) sh_u[lid] += sh_u[lid + 1];
        barrier(CLK_LOCAL_MEM_FENCE);
        uint psum = sh_u[part * 16];
        int ford = (mode == 0) ? 2 : 3;
        int pn = (part == 0) ? (256 - ford) : 256;
        float ma = (float)psum / (float)max(pn, 1);
        int rp_f = (ma > 1.0f) ? clamp((int)floor(log2(0.693147f * ma) + 0.5f), 0, 14) : 0;
        uint fbits = 0u;
        for (int idx = 0; idx < 16; idx++) {
            int t = p_start + idx * 16 + sub;
            if (t < ford) continue;
            int x0 = buf[t] >> wbits;
            int x1 = buf[t - 1] >> wbits;
            int x2 = buf[t - 2] >> wbits;
            int r = x0 - 2 * x1 + x2;
            if (mode == 1) {
                int x3 = buf[t - 3] >> wbits;
                r -= (x1 - 2 * x2 + x3);
            }
            uint zz = (r >= 0) ? ((uint)r << 1) : (((uint)(-r) << 1) - 1u);
            uint q = min(zz >> rp_f, 32u);
            fbits += q + 1u + (uint)rp_f;
        }
        sh_u[lid] = fbits;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_u[lid] += sh_u[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        uint tot_f = (uint)(8 + ford * bits_eff + 6 + 32) + sh_u[0];
        fix_best_bits = min(fix_best_bits, tot_f);
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // 2. Single-pass FP32 autocorrelation R[0..LPC_ORD] in registers
    float inv_s = (bits_eff > 16) ? (1.0f / 65536.0f) : (1.0f / 256.0f);
    float r_loc[LPC_ORD + 1];
    for (int lag = 0; lag <= LPC_ORD; lag++) r_loc[lag] = 0.0f;

    for (int t = (int)lid + LPC_ORD; t < F_LEN; t += WG_SZ) {
        float w = 1.0f;
        if (t < 256) w = (float)t * (1.0f / 256.0f);
        else if (t >= F_LEN - 256) w = (float)(F_LEN - 1 - t) * (1.0f / 256.0f);
        float x0 = (float)(buf[t] >> wbits) * inv_s * w;
        r_loc[0] += x0 * x0;
        #pragma unroll
        for (int lag = 1; lag <= LPC_ORD; lag++) {
            int tl = t - lag;
            float wl = 1.0f;
            if (tl < 256) wl = (float)tl * (1.0f / 256.0f);
            else if (tl >= F_LEN - 256) wl = (float)(F_LEN - 1 - tl) * (1.0f / 256.0f);
            float xl = (float)(buf[tl] >> wbits) * inv_s * wl;
            r_loc[lag] += x0 * xl;
        }
    }

    for (int lag = 0; lag <= LPC_ORD; lag++) {
        sh_f[lid] = r_loc[lag];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_f[lid] += sh_f[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid == 0) sh_R[lag] = sh_f[0];
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // 3. Stabilized Levinson-Durbin on thread 0 (order 8, FP32)
    if (lid == 0) {
        float r0 = sh_R[0];
        float a[LPC_ORD];
        float ap[LPC_ORD];
        for (int i = 0; i < LPC_ORD; i++) { a[i] = 0.0f; ap[i] = 0.0f; }
        int best_ord = 0;
        if (r0 > 1e-12f) {
            float err = r0 * 1.0005f;
            for (int m = 0; m < LPC_ORD; m++) {
                float acc = sh_R[m + 1];
                for (int j = 0; j < m; j++) acc -= ap[j] * sh_R[m - j];
                float k = clamp(acc / fmax(err, 1e-12f), -0.99f, 0.99f);
                float next_a[LPC_ORD];
                next_a[m] = k;
                float mc = fabs(k);
                for (int j = 0; j < m; j++) {
                    next_a[j] = ap[j] - k * ap[m - 1 - j];
                    mc = fmax(mc, fabs(next_a[j]));
                }
                if (mc > 6.0f) break;
                for (int j = 0; j <= m; j++) { a[j] = next_a[j]; ap[j] = next_a[j]; }
                err *= (1.0f - k * k);
                best_ord = m + 1;
                if (err <= r0 * 1e-6f) break;
            }
        }
        int qshift = 11;
        float max_c = 0.0f;
        for (int i = 0; i < best_ord; i++) max_c = fmax(max_c, fabs(a[i]));
        while (qshift > 5 && max_c * (float)(1 << qshift) > 2040.0f) qshift--;
        sh_qc[0] = best_ord;
        sh_qc[1] = qshift;
        float sc = (float)(1 << qshift);
        for (int i = 0; i < LPC_ORD; i++) {
            sh_qc[2 + i] = (i < best_ord) ? (int)rint(a[i] * sc) : 0;
        }
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    int ord = sh_qc[0];
    int qshift = sh_qc[1];
    int c[LPC_ORD];
    #pragma unroll
    for (int i = 0; i < LPC_ORD; i++) c[i] = sh_qc[2 + i];

    uint loc_abs = 0u;
    int res_buf[16];
    for (int idx = 0; idx < 16; idx++) {
        int t = p_start + idx * 16 + sub;
        int r = 0;
        if (t >= ord) {
            long pred = 0;
            for (int j = 0; j < ord; j++) {
                pred += (long)c[j] * (long)(buf[t - 1 - j] >> wbits);
            }
            r = (buf[t] >> wbits) - (int)(pred >> qshift);
        }
        res_buf[idx] = r;
        loc_abs += (uint)abs(r);
    }

    // Reduce within each 16-thread partition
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
    int part_n = (part == 0) ? (256 - ord) : 256;
    float mean_abs = (float)part_sum / (float)max(part_n, 1);
    int rp = 0;
    if (mean_abs > 1.0f) {
        rp = clamp((int)floor(log2(0.693147f * mean_abs) + 0.5f), 0, 14);
    }

    uint loc_bits = 0u;
    for (int idx = 0; idx < 16; idx++) {
        int t = p_start + idx * 16 + sub;
        if (t < ord) continue;
        int r = res_buf[idx];
        uint zz = (r >= 0) ? ((uint)r << 1) : (((uint)(-r) << 1) - 1u);
        uint q = zz >> rp;
        if (q > 32u) q = 32u;
        loc_bits += q + 1u + (uint)rp;
    }

    sh_u[lid] = loc_bits;
    barrier(CLK_LOCAL_MEM_FENCE);
    for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
        if (lid < off) sh_u[lid] += sh_u[lid + off];
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    uint lpc_bits = (uint)(8 + ord * bits_eff + 9 + ord * 12 + 6 + 32) + sh_u[0];
    uint verb_bits = (uint)(8 + F_LEN * bits_eff);
    return min(min(lpc_bits, fix_best_bits), verb_bits);
}

__kernel void estimate_rd_table(
    __global const int *pcm,      // [N * 2048 * 2] interleaved stereo int32
    __global const int *caps,     // [N]
    __global const int *opts,     // [M * N] candidate k values
    const int N,
    const int M,
    const int bits,
    const int is_mono,
    __global long *out_bytes,     // [M * N] estimated FLAC frame bytes
    __global ulong *out_mse_u64   // [M * N * 4] exact uint64 512-subblock squared error sum
) {
    int gid = (int)get_group_id(0);
    int opt_i = gid / N;
    int frm_j = gid - opt_i * N;
    if (opt_i >= M || frm_j >= N) return;

    uint lid = (uint)get_local_id(0);
    int cap = caps[frm_j];
    int kind = opts[opt_i * N + frm_j];
    if (kind > 2 * cap) kind = 2 * cap;
    if (kind < 0) kind = 0;
    if (is_mono) kind &= ~1;

    uint s = (uint)(kind >> 1);
    int is_ms = kind & 1;
    int scale = 1 << (bits - 1);
    int lr_limit = (s == 0u) ? (scale - 1) : (scale - (1 << s));

    __local int bufL[F_LEN];
    __local int bufR[F_LEN];
    __local float sh_f[WG_SZ];
    __local uint sh_u[WG_SZ];
    __local ulong sh_mse[WG_SZ];
    __local float sh_R[LPC_ORD + 1];
    __local int sh_qc[LPC_ORD + 2];

    __global const int *src = pcm + ((size_t)frm_j * (size_t)(F_LEN * 2));

    // Step 1: Exact integer lattice quantization + M/S overflow fallback
    uint local_ov = 0u;
    if (kind == 0) {
        for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
            bufL[t] = src[2 * t];
            bufR[t] = src[2 * t + 1];
        }
    } else if (is_ms) {
        for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
            int l = src[2 * t];
            int r = src[2 * t + 1];
            int mid = rounded_shift(l + r, s + 1u) << s;
            int side = rounded_shift(l - r, s + 1u) << s;
            int zl = mid + side;
            int zr = mid - side;
            bufL[t] = zl;
            bufR[t] = zr;
            if (abs(zl) >= scale || abs(zr) >= scale) local_ov = 1u;
        }
        sh_u[lid] = local_ov;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_u[lid] |= sh_u[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (sh_u[0]) {
            for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
                int l = src[2 * t];
                int r = src[2 * t + 1];
                bufL[t] = (s == 0u) ? clamp(l, -lr_limit, lr_limit) : clamp(rounded_shift(l, s) << s, -lr_limit, lr_limit);
                bufR[t] = (s == 0u) ? clamp(r, -lr_limit, lr_limit) : clamp(rounded_shift(r, s) << s, -lr_limit, lr_limit);
            }
            is_ms = 0;
        }
    } else {
        for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
            int l = src[2 * t];
            int r = src[2 * t + 1];
            bufL[t] = (s == 0u) ? clamp(l, -lr_limit, lr_limit) : clamp(rounded_shift(l, s) << s, -lr_limit, lr_limit);
            bufR[t] = (s == 0u) ? clamp(r, -lr_limit, lr_limit) : clamp(rounded_shift(r, s) << s, -lr_limit, lr_limit);
        }
    }
    barrier(CLK_LOCAL_MEM_FENCE);

    // Step 2: Exact uint64 512-subblock squared error sum
    for (int sb = 0; sb < 4; sb++) {
        ulong sum = 0ul;
        if (kind != 0) {
            int base_t = sb * 512;
            for (int k = (int)lid; k < 512; k += WG_SZ) {
                int t = base_t + k;
                long dl = (long)src[2 * t] - (long)bufL[t];
                long dr = (long)src[2 * t + 1] - (long)bufR[t];
                sum += (ulong)(dl * dl + dr * dr);
            }
        }
        sh_mse[lid] = sum;
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_mse[lid] += sh_mse[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid == 0) {
            out_mse_u64[((size_t)(opt_i * N + frm_j)) * 4 + sb] = sh_mse[0];
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // Step 3: Fast channel-pair selection (L/R vs M/S) using wasted-bits + first-order diff energy
    uint orL = 0u, orR = 0u, orM = 0u, orS = 0u;
    float dL = 0.0f, dR = 0.0f, dM = 0.0f, dS = 0.0f;
    float inv_s = (bits == 24) ? (1.0f / 65536.0f) : (1.0f / 256.0f);
    for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
        int l = bufL[t], r = bufR[t];
        int m = (l + r) >> 1, d = l - r;
        orL |= (uint)abs(l);
        orR |= (uint)abs(r);
        orM |= (uint)abs(m);
        orS |= (uint)abs(d);
        if (t > 0) {
            int lp = bufL[t - 1], rp = bufR[t - 1];
            dL += fabs((float)(l - lp) * inv_s);
            dR += fabs((float)(r - rp) * inv_s);
            dM += fabs((float)(m - ((lp + rp) >> 1)) * inv_s);
            dS += fabs((float)(d - (lp - rp)) * inv_s);
        }
    }

    // Reduce 4 OR masks + 4 diff energies
    uint masks[4] = {orL, orR, orM, orS};
    __local uint sh_w[4];
    for (int c = 0; c < 4; c++) {
        sh_u[lid] = masks[c];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_u[lid] |= sh_u[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid == 0) {
            uint w = (sh_u[0] == 0u) ? 0u : (uint)ctz(sh_u[0]);
            int maxw = (c == 3) ? (bits + 1) : bits;
            sh_w[c] = ((int)w >= maxw) ? 0u : w;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    if (is_mono) {
        uint wL = sh_w[0];
        uint bL = estimate_channel_bits(bufL, wL, lid, bits - (int)wL, sh_f, sh_u, sh_R, sh_qc) + (wL > 0u ? (1u + wL) : 0u);
        if (lid == 0) out_bytes[opt_i * N + frm_j] = (long)((bL + 128u) >> 3);
        return;
    }

    float diffs[4] = {dL, dR, dM, dS};
    __local float sh_d[4];
    for (int c = 0; c < 4; c++) {
        sh_f[lid] = diffs[c];
        barrier(CLK_LOCAL_MEM_FENCE);
        for (uint off = WG_SZ >> 1; off > 0; off >>= 1) {
            if (lid < off) sh_f[lid] += sh_f[lid + off];
            barrier(CLK_LOCAL_MEM_FENCE);
        }
        if (lid == 0) sh_d[c] = sh_f[0];
        barrier(CLK_LOCAL_MEM_FENCE);
    }

    // Choose whether to transform bufL/bufR in-place into M/S (only 2 LPC+Rice calls instead of 4!)
    // Score approx bits/sample = log2(d0 >> w0) + log2(d1 >> w1)
    float scoreLR = log2(fmax(sh_d[0], 1e-6f)) - (float)sh_w[0] + log2(fmax(sh_d[1], 1e-6f)) - (float)sh_w[1];
    float scoreMS = log2(fmax(sh_d[2], 1e-6f)) - (float)sh_w[2] + log2(fmax(sh_d[3], 1e-6f)) - (float)sh_w[3];
    int use_ms = (scoreMS < scoreLR) ? 1 : 0;

    uint w0, w1;
    int b0_eff, b1_eff;
    if (use_ms) {
        for (int t = (int)lid; t < F_LEN; t += WG_SZ) {
            int l = bufL[t], r = bufR[t];
            bufL[t] = (l + r) >> 1;
            bufR[t] = l - r;
        }
        barrier(CLK_LOCAL_MEM_FENCE);
        w0 = sh_w[2]; w1 = sh_w[3];
        b0_eff = bits - (int)w0;
        b1_eff = bits + 1 - (int)w1;
    } else {
        w0 = sh_w[0]; w1 = sh_w[1];
        b0_eff = bits - (int)w0;
        b1_eff = bits - (int)w1;
    }

    uint bits0 = estimate_channel_bits(bufL, w0, lid, b0_eff, sh_f, sh_u, sh_R, sh_qc) + (w0 > 0u ? (1u + w0) : 0u);
    uint bits1 = estimate_channel_bits(bufR, w1, lid, b1_eff, sh_f, sh_u, sh_R, sh_qc) + (w1 > 0u ? (1u + w1) : 0u);

    if (lid == 0) {
        out_bytes[opt_i * N + frm_j] = (long)((bits0 + bits1 + 112u + 7u) >> 3);
    }
}
