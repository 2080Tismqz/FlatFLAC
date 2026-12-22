"""Flat integer-lattice FLAC RDO engine (16-bit & 24-bit, deduplicated metering, safety checks)."""
from __future__ import annotations
import io
import math
import subprocess
from pathlib import Path
import numpy as np
import soundfile as sf
from scipy.fft import rfft
from src.flac_pack import features, packets, stream

ROOT = Path(__file__).resolve().parents[1]
F = 2048  # fixed FLAC block size

def kinds_for_bits(bits: int) -> np.ndarray:
    if bits == 24:
        return np.array([0] + list(range(8, 37)), dtype=np.int32)
    if bits == 16:
        return np.array([0] + list(range(2, 21)), dtype=np.int32)
    raise ValueError(f"Unsupported bits={bits}")

def read_pcm(path: Path | str, expected_bits: int | None = None):
    """Read stereo PCM as exact signed integer int32 in [-2^(b-1), 2^(b-1)-1]."""
    p = Path(path)
    info = sf.info(str(p))
    bits = 24 if "24" in info.subtype else (16 if "16" in info.subtype else 0)
    if expected_bits is not None:
        assert bits == expected_bits, f"Expected {expected_bits}-bit, got {info.subtype} for {p}"
    if bits == 24:
        x, fs = sf.read(str(p), dtype="int32", always_2d=True)
        x = np.ascontiguousarray(x >> 8, dtype=np.int32)
    elif bits == 16:
        x, fs = sf.read(str(p), dtype="int16", always_2d=True)
        x = np.ascontiguousarray(x.astype(np.int32), dtype=np.int32)
    else:
        raise ValueError(f"Unsupported subtype {info.subtype}")
    assert x.ndim == 2 and x.shape[1] == 2, f"Expected stereo, got {x.shape}"
    return x, fs, bits

def setup_frames(x: np.ndarray, bits: int):
    """Pad stereo int32 PCM to multiple of 2048, compute per-frame cap, 512-sample ceil, and rms."""
    assert x.ndim == 2 and x.shape[1] == 2 and x.dtype == np.int32 and len(x) > 0
    S = 1 << (bits - 1)
    assert int(x.min()) >= -S and int(x.max()) <= S - 1, f"Input out of {bits}-bit range"
    n = len(x)
    pad = (-n) % F
    a = np.pad(x, ((0, pad), (0, 0))).reshape(-1, F, 2)
    sub = a.reshape(-1, 4, 512, 2).astype(np.float64) / S
    rms = np.sqrt(np.mean(sub * sub, axis=2))  # (N, 4, 2)
    floor_val = (16.0 / S) if bits == 24 else (1.0 / S)
    ceil = np.maximum(rms * 0.05, floor_val)  # (N, 4, 2)
    # Largest shift s such that 0.5 * 2^s / S <= min(ceil) => s <= floor(log2(2*S*min(ceil)))
    max_s = bits - 6  # 18 for 24-bit, 10 for 16-bit
    cmin = np.min(ceil, axis=(1, 2))
    cap = np.clip(np.floor(np.log2(np.maximum(cmin * (2.0 * S), 1.0))).astype(np.int32), 0, max_s)
    return a, cap, ceil, rms

def render_frames(a: np.ndarray, cap: np.ndarray, k: np.ndarray, bits: int):
    """Render candidate index k (shape (N,)) for each 2048-sample frame.
    Returns (y, ms_overflow_count).
    Exact integer lattice parity across 16-bit and 24-bit PCM.
    """
    S = 1 << (bits - 1)
    k = np.minimum(np.asarray(k, dtype=np.int32), 2 * cap)
    s = np.maximum(k // 2, 0)
    q = (1 << s)[:, None, None].astype(np.int64)
    a64 = a.astype(np.int64)
    lim = ((S - 1) // q) * q
    # L/R flat quantization
    y = np.clip(np.rint(a64 / q).astype(np.int64) * q, -lim, lim)
    ms_mask = (k > 0) & ((k & 1) == 1)
    ms_overflow = 0
    if np.any(ms_mask):
        idx = np.flatnonzero(ms_mask)
        l = a64[idx, :, 0]
        r = a64[idx, :, 1]
        qi = q[idx, :, 0]
        mid = np.rint((l + r) / (2.0 * qi)).astype(np.int64) * qi
        side = np.rint((l - r) / (2.0 * qi)).astype(np.int64) * qi
        left = mid + side
        right = mid - side
        bad = np.any((np.abs(left) >= S) | (np.abs(right) >= S), axis=1)
        ms_overflow = int(np.count_nonzero(bad))
        good = idx[~bad]
        if len(good):
            y[good, :, 0] = left[~bad]
            y[good, :, 1] = right[~bad]
    zero_mask = k == 0
    if np.any(zero_mask):
        y[zero_mask] = a64[zero_mask]
    return np.ascontiguousarray(y, dtype=np.int32), ms_overflow

def frame_mse_and_check(y: np.ndarray, a: np.ndarray, ceil: np.ndarray, bits: int, check_bounds: bool = True):
    """Compute per-512-subblock MSE (shape (N, 4)) and optionally assert max(|e|) <= ceil."""
    S = 1 << (bits - 1)
    e = (y.astype(np.float64) - a.astype(np.float64)).reshape(-1, 4, 512, 2) / S
    # Odd k <= 2*cap-1 gives an M/S error of at most 2**(cap-1).
    # At the rails, symmetric LR clipping also needs the symmetric headroom bound.
    if check_bounds and np.any(np.max(np.abs(e), axis=2) > ceil + 1e-9):
        raise ValueError("Reconstructed channel exceeds the sample error bound")
    mse = np.mean(e * e, axis=(2, 3))  # (N, 4)
    return mse, np.max(np.abs(e), axis=2)  # (N, 4, 2)

def choose_lagrangian(rates: np.ndarray, mse: np.ndarray, sig: np.ndarray, n_samples: int, fs: int,
                      header_bytes: int, target_kbps: float, beta: float = 0.8, mask: np.ndarray | None = None):
    """Whole-track Lagrangian bit allocation across candidate table rates (C, N) and mse (C, N, 4).
    Explicitly reports feasibility and minimum achievable bitrate.
    """
    budget = int(round(target_kbps * 125.0 * n_samples / fs)) - int(header_bytes)
    # Weighted distortion per candidate & frame: sum over 4 subblocks
    weight = np.power(sig + 1e-7, -beta)  # (N, 4)
    cost = np.sum(mse * weight[None, :, :], axis=2)  # (C, N)
    if mask is not None:
        cost = np.where(mask, cost, np.inf)
    r_mat = np.where(np.isfinite(cost), rates, np.iinfo(np.int64).max // 4)

    # Minimum achievable frame bytes (cheapest legal candidate per frame)
    cheap_idx = np.argmin(r_mat, axis=0)
    min_frame_bytes = int(rates[cheap_idx, np.arange(rates.shape[1])].sum())
    min_total_bytes = min_frame_bytes + int(header_bytes)
    min_kbps = min_total_bytes * fs / 125.0 / n_samples

    # Maximum quality (minimum distortion)
    best_q_idx = np.argmin(cost, axis=0)
    q_bytes = int(rates[best_q_idx, np.arange(rates.shape[1])].sum())

    if min_frame_bytes > budget:
        # Infeasible: even cheapest candidates exceed budget!
        return cheap_idx, {
            "infeasible": True,
            "framebytes": min_frame_bytes,
            "total_bytes": min_total_bytes,
            "kbps": min_kbps,
            "min_achievable_bytes": min_total_bytes,
            "min_achievable_kbps": min_kbps,
            "overshoot_bytes": min_frame_bytes - budget,
            "overshoot_kbps": (min_frame_bytes - budget) * fs / 125.0 / n_samples,
            "cost": float(cost[cheap_idx, np.arange(rates.shape[1])].sum()),
            "lam": float("inf"),
        }

    if q_bytes <= budget:
        tot = q_bytes + int(header_bytes)
        return best_q_idx, {
            "infeasible": False,
            "framebytes": q_bytes,
            "total_bytes": tot,
            "kbps": tot * fs / 125.0 / n_samples,
            "min_achievable_bytes": min_total_bytes,
            "min_achievable_kbps": min_kbps,
            "overshoot_bytes": q_bytes - budget,
            "overshoot_kbps": (q_bytes - budget) * fs / 125.0 / n_samples,
            "cost": float(cost[best_q_idx, np.arange(rates.shape[1])].sum()),
            "lam": 0.0,
        }

    # Bisection on lambda >= 0
    lo, hi = 0.0, 1e-12
    while True:
        c = np.argmin(cost + hi * rates, axis=0)
        if int(rates[c, np.arange(rates.shape[1])].sum()) <= budget or hi > 1e12:
            break
        hi *= 2.0
    for _ in range(56):
        mid = 0.5 * (lo + hi)
        c = np.argmin(cost + mid * rates, axis=0)
        if int(rates[c, np.arange(rates.shape[1])].sum()) > budget:
            lo = mid
        else:
            hi = mid
    c = np.argmin(cost + hi * rates, axis=0)
    fb = int(rates[c, np.arange(rates.shape[1])].sum())
    tot = fb + int(header_bytes)
    return c, {
        "infeasible": False,
        "framebytes": fb,
        "total_bytes": tot,
        "kbps": tot * fs / 125.0 / n_samples,
        "min_achievable_bytes": min_total_bytes,
        "min_achievable_kbps": min_kbps,
        "overshoot_bytes": fb - budget,
        "overshoot_kbps": (fb - budget) * fs / 125.0 / n_samples,
        "cost": float(cost[c, np.arange(rates.shape[1])].sum()),
        "lam": float(hi),
    }

def build_options(center: np.ndarray, cap: np.ndarray, bits: int) -> np.ndarray:
    """Build 9-slot candidate list [0, 2*cap, center-3..center+3], clamped to valid k."""
    k_max_global = 36 if bits == 24 else 20
    k_min_nonzero = 8 if bits == 24 else 2
    center = np.rint(center).astype(np.int32)
    rows = [np.zeros_like(cap), 2 * cap]
    for d in range(-3, 4):
        kk = np.clip(center + d, 0, np.minimum(2 * cap, k_max_global))
        # Map any k in (0, k_min_nonzero) to 0 (lossless) or k_min_nonzero
        kk = np.where((kk > 0) & (kk < k_min_nonzero), k_min_nonzero, kk)
        kk = np.minimum(kk, 2 * cap)
        rows.append(kk)
    return np.stack(rows, axis=0)  # (9, N)

def meter_options_dedup(a: np.ndarray, cap: np.ndarray, ceil: np.ndarray, opts: np.ndarray,
                        n_samples: int, fs: int, bits: int):
    """Meter an (M, N) candidate grid while DEDUPLICATING repeated (frame, k) pairs!
    Returns: rates (M, N), mse (M, N, 4), header_bytes, stats dict.
    """
    M, N = opts.shape
    rates = np.zeros((M, N), dtype=np.int64)
    mses = np.zeros((M, N, 4), dtype=np.float64)
    header_bytes = 0
    total_ms_overflow = 0
    # Cache per frame: k -> (rate, mse_4)
    # Group frames that still need evaluation into minimal libFLAC passes!
    # For each row i, check which frames have an unseen k; if ALL frames in row i are already cached, skip the libFLAC pass completely!
    seen_rate = [dict() for _ in range(N)]
    seen_mse = [dict() for _ in range(N)]
    libflac_passes = 0
    unique_evals = 0

    for i in range(M):
        k_row = opts[i]
        need = np.array([int(k_row[j]) not in seen_rate[j] for j in range(N)], dtype=bool)
        if not np.any(need):
            for j in range(N):
                kj = int(k_row[j])
                rates[i, j] = seen_rate[j][kj]
                mses[i, j] = seen_mse[j][kj]
            continue
        # Evaluate only once per pass (for cached frames, we still pass valid PCM to keep frame numbers intact,
        # or reuse rendered PCM — libFLAC processes the whole stream in one fast C call).
        y, ov = render_frames(a, cap, k_row, bits)
        total_ms_overflow += ov
        mse_i, _ = frame_mse_and_check(y, a, ceil, bits, check_bounds=False)
        h, frames = packets(y.reshape(-1, 2)[:n_samples], fs, bits, 1, block=F)
        header_bytes = len(h)
        libflac_passes += 1
        for j in range(N):
            kj = int(k_row[j])
            if need[j]:
                seen_rate[j][kj] = len(frames[j])
                seen_mse[j][kj] = mse_i[j]
                unique_evals += 1
            rates[i, j] = seen_rate[j][kj]
            mses[i, j] = seen_mse[j][kj]

    unique_per_frame = np.array([len(d) for d in seen_rate], dtype=np.float64)
    return rates, mses, header_bytes, {
        "libflac_passes": libflac_passes,
        "total_unique_frame_cands": unique_evals,
        "mean_unique_cands_per_frame": float(unique_per_frame.mean()),
        "ms_overflow_evals": total_ms_overflow,
    }

def formula_pilot_center(a: np.ndarray, cap: np.ndarray, ceil: np.ndarray, rms: np.ndarray,
                         n_samples: int, fs: int, bits: int, target_kbps: float, beta: float = 0.8):
    """Adaptive-sign 2-pilot formula calibration generalized to 16/24-bit."""
    sig = np.mean(rms * rms, axis=2)  # (N, 4)
    w = np.power(sig + 1e-7, -beta)
    base_k = -np.log2(np.mean(w, axis=1))
    k_mid = 24.0 if bits == 24 else 12.0
    k_min = 8 if bits == 24 else 2
    k_max = 36 if bits == 24 else 20
    k_base = base_k - np.median(base_k) + k_mid

    def clamp_k(kf):
        return np.minimum(np.clip(np.rint(kf).astype(np.int32), k_min, k_max), 2 * cap)

    k0 = clamp_k(k_base)
    y0, ov0 = render_frames(a, cap, k0, bits)
    mse0, _ = frame_mse_and_check(y0, a, ceil, bits, check_bounds=False)
    h, fr0 = packets(y0.reshape(-1, 2)[:n_samples], fs, bits, 1, block=F)
    header_bytes = len(h)
    r0_arr = np.array([len(fr) for fr in fr0], dtype=np.int64)
    r0_kbps = float(r0_arr.sum() + header_bytes) * fs / 125.0 / n_samples

    step0 = 5 if bits == 24 else 3
    step = -step0 if r0_kbps < target_kbps else step0
    k1 = clamp_k(k_base + step)
    y1, ov1 = render_frames(a, cap, k1, bits)
    mse1, _ = frame_mse_and_check(y1, a, ceil, bits, check_bounds=False)
    _, fr1 = packets(y1.reshape(-1, 2)[:n_samples], fs, bits, 1, block=F)
    r1_arr = np.array([len(fr) for fr in fr1], dtype=np.int64)
    r1_kbps = float(r1_arr.sum() + header_bytes) * fs / 125.0 / n_samples

    slope = max((r0_kbps - r1_kbps) / step, float(fs) / 4000.0)
    bias = float(np.clip((r0_kbps - target_kbps) / slope, -14.0, 14.0))
    center = k_base + bias
    pilot_info = {
        "pilot_k": (k0, k1),
        "pilot_rates": [r0_arr, r1_arr],
        "pilot_mses": [mse0, mse1],
        "pilot0_kbps": r0_kbps,
        "pilot1_kbps": r1_kbps,
        "pilot_slope_kbps": slope,
        "pilot_intercept_kbps": r0_kbps - slope * float(np.mean(k0)),
        "pilot_bias": bias,
        "pilot_ms_overflow": ov0 + ov1,
        "header_bytes": header_bytes,
    }
    return center, pilot_info

def encode_with_fallback(x: np.ndarray, y: np.ndarray, fs: int, bits: int, verify_flac: bool = True):
    """Pack y into standard FLAC -8 (block=2048), fall back to original PCM if lossy >= lossless."""
    buf_lossy = stream(y, fs, bits, "L8", block=F)
    buf_orig = stream(x, fs, bits, "L8", block=F)
    used_fallback = False
    if len(buf_lossy) >= len(buf_orig):
        buf = buf_orig
        y_out = x.copy()
        used_fallback = True
    else:
        buf = buf_lossy
        y_out = y
    if verify_flac:
        dec, sr = sf.read(io.BytesIO(buf), dtype="int32" if bits == 24 else "int16", always_2d=True)
        dec_i = (dec >> 8) if bits == 24 else dec.astype(np.int32)
        assert sr == fs and np.array_equal(dec_i, y_out), "Decoded PCM mismatch!"
    return buf, y_out, used_fallback, len(buf_orig)

def compute_metrics(x: np.ndarray, y: np.ndarray, fs: int, bits: int) -> dict:
    """Compute audio quality metrics + worst 1% frame SNR + rail/neg-fullscale stats."""
    S = 1 << (bits - 1)
    ref = x.astype(np.float32) / S
    deg = y.astype(np.float32) / S
    from src.metrics import compute_segsnr_stats
    seg, p10 = compute_segsnr_stats(ref.T, deg.T)

    # Worst 1% 512-sample active frames
    n_blk = len(x) // 512
    rb = ref[: n_blk * 512].reshape(n_blk, 512, 2)
    eb = (ref - deg)[: n_blk * 512].reshape(n_blk, 512, 2)
    sig_e = np.sum(rb * rb, axis=(1, 2), dtype=np.float64)
    err_e = np.sum(eb * eb, axis=(1, 2), dtype=np.float64)
    active = sig_e > 1e-6 * 512 * 2
    if np.any(active):
        frame_snr = 10.0 * np.log10((sig_e[active] + 1e-18) / (err_e[active] + 1e-18))
        p01 = float(np.percentile(frame_snr, 1.0))
        worst_frame_snr = float(np.min(frame_snr))
    else:
        p01 = 0.0
        worst_frame_snr = 0.0

    # STFT 2048 Hann hop 512
    def views(z):
        return np.lib.stride_tricks.sliding_window_view(
            np.pad(z.T, ((0, 0), (1024, 1024))), 2048, axis=-1
        )[:, ::512]
    u = views(ref)
    v = views(deg)
    w = np.hanning(2049)[:-1] / 1024.0
    f = np.fft.rfftfreq(2048, 1.0 / fs)
    hf = (f >= 4000.0) & (f <= 20000.0)
    p = np.zeros(len(f), dtype=np.float64)
    e_spec = np.zeros(len(f), dtype=np.float64)
    lsd_vals = []
    for j in range(0, u.shape[1], 512):
        a_f = rfft(u[:, j : j + 512] * w)
        b_f = rfft(v[:, j : j + 512] * w)
        p += (np.abs(a_f) ** 2).sum((0, 1))
        e_spec += (np.abs(a_f - b_f) ** 2).sum((0, 1))
        err_db = 10.0 * np.log10((np.abs(a_f[:, :, hf]) ** 2 + 1e-12) / (np.abs(b_f[:, :, hf]) ** 2 + 1e-12))
        lsd_vals.extend(np.sqrt(np.mean(err_db ** 2, axis=2)).ravel())

    def band(lo, hi):
        m = (f >= lo) & (f < hi)
        return float(10.0 * np.log10((p[m].sum() + 1e-18) / (e_spec[m].sum() + 1e-18)))

    sig_tot = float(np.sum(ref.astype(np.float64) ** 2))
    err_tot = float(np.sum((ref.astype(np.float64) - deg.astype(np.float64)) ** 2))
    snr = float(10.0 * np.log10((sig_tot + 1e-18) / (err_tot + 1e-18))) if err_tot > 0 else 144.0
    rail_new = int(np.count_nonzero(((y <= -S) | (y >= S - 1)) & ((x > -S) & (x < S - 1))))
    neg_full = int(np.count_nonzero(y == -S))
    return {
        "snr": snr,
        "seg": float(seg),
        "p10": float(p10),
        "p01": p01,
        "worst_frame_snr": worst_frame_snr,
        "ib": band(0, 20000),
        "bass": band(20, 250),
        "air": band(16000, 20000),
        "lsd": float(np.mean(lsd_vals)),
        "rail_new": rail_new,
        "neg_full": neg_full,
    }
