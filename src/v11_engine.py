"""FlatFLAC v1.1 hybrid RDO engine: deterministic CPU + Vulkan Compute + OpenCL GPU backends."""
from __future__ import annotations

import math
from src.s20 import extra, improve
from concurrent.futures import ThreadPoolExecutor
from typing import Optional
import numpy as np

from src.flat_lattice import build_options, choose_lagrangian
from src.flac_pack import SUPPORTED_RATES, assemble, packets, setup as init_flac, stream
from src.lattice_policy import propose
from src.native_bridge import render, rust_render, setup


class BudgetError(Exception):
    """Raised when a requested bitrate or constraint is infeasible."""


class RdEstimatorBackend:
    """Abstract R-D table estimator backend (CPU / Vulkan Compute / OpenCL)."""

    name: str = "cpu"
    device_name: str = "CPU"
    is_gpu: bool = False

    def render_frames(self, a: np.ndarray, cap: np.ndarray, k: np.ndarray, b: int):
        return rust_render(a, cap, k, b)

    def estimate_rd_matrix(
        self, a: np.ndarray, cap: np.ndarray, opts: np.ndarray, bits: int, is_mono: bool = False
    ) -> tuple[np.ndarray, np.ndarray]:
        raise NotImplementedError


class CpuRdBackend(RdEstimatorBackend):
    """Deterministic CPU reference backend (Rust integer lattice + C stats + real libFLAC -8)."""

    def __init__(self, kernel: str = "rust"):
        if kernel not in ("rust", "c"):
            raise ValueError(f"Unsupported CPU kernel: {kernel}")
        self.name = "cpu"
        self.device_name = "CPU"
        self.is_gpu = False
        self._fn = rust_render if kernel == "rust" else render

    def render_frames(self, a: np.ndarray, cap: np.ndarray, k: np.ndarray, b: int):
        return self._fn(a, cap, k, b)


class VulkanRdBackend(RdEstimatorBackend):
    """Vulkan 1.1 Compute backend with embedded precompiled SPIR-V (zero SDK/compiler at runtime)."""

    def __init__(self, device: int = 0):
        from src.gpu_vulkan import get_vulkan_context
        self._ctx = get_vulkan_context(device)
        self.name = "vulkan"
        self.device_name = self._ctx.device_name
        self.is_gpu = True

    def estimate_rd_matrix(self, a, cap, opts, bits, is_mono=False):
        return self._ctx.estimate_rd_matrix(a, cap, opts, bits, is_mono=is_mono)


class OpenClRdBackend(RdEstimatorBackend):
    """Zero-dependency OpenCL 1.2+ backend (dynamic OpenCL.dll / libOpenCL.so.1)."""

    def __init__(self, device: int = 0):
        from src.gpu_opencl import get_opencl_context
        self._ctx = get_opencl_context(device)
        self.name = "opencl"
        self.device_name = self._ctx.device_name
        self.is_gpu = True

    def estimate_rd_matrix(self, a, cap, opts, bits, is_mono=False):
        return self._ctx.estimate_rd_matrix(a, cap, opts, bits, is_mono=is_mono)


def create_backend(
    name: str = "auto",
    device: int = 0,
    duration_s: float = 0.0,
    batch: bool = False,
) -> RdEstimatorBackend:
    """Select an R-D estimator backend.

    In 'auto' mode: short single files (< 30 s) stay on CPU to avoid GPU init overhead;
    longer files or batch runs try Vulkan -> OpenCL -> CPU fallback seamlessly.
    """
    norm = (name or "auto").lower()
    if norm == "cpu":
        return CpuRdBackend("rust")
    if norm == "vulkan":
        return VulkanRdBackend(device)
    if norm == "opencl":
        return OpenClRdBackend(device)
    if norm == "auto":
        if not batch and duration_s < 30.0:
            return CpuRdBackend("rust")
        for cls in (VulkanRdBackend, OpenClRdBackend):
            try:
                return cls(device)
            except Exception:
                continue
        return CpuRdBackend("rust")
    raise ValueError(f"Unknown backend: {name} (expected auto|cpu|vulkan|opencl)")


class FrameRDTable:
    """Cross-probe persistent cache for (frame_idx, k) -> (rate_bytes, mse_4, packet_bytes)."""

    def __init__(self, x: np.ndarray, fs: int, b: int, backend: RdEstimatorBackend, workers: int = 8):
        init_flac()
        self.x = x
        self.fs = fs
        self.b = b
        self.n = len(x)
        self.channels = x.shape[1]
        self.mono = (self.channels == 1)
        self.backend = backend
        self.workers = workers

        x_work = np.ascontiguousarray(np.repeat(x, 2, axis=1)) if self.mono else x
        self.a, self.cap, self.sig = setup(x_work, b)
        self.N = len(self.a)
        self.sig_f32d = self.sig.astype("f").astype("d")

        scale = float(1 << (b - 1))
        sig_sum = 0.0
        for pos in range(0, self.n, 262144):
            chunk = x[pos:pos + 262144].astype(np.float64)
            sig_sum += float(np.sum(chunk * chunk))
        factor = 2.0 if self.mono else 1.0
        self.total_sig_norm = (sig_sum * factor) / (1024.0 * scale * scale)
        self.is_silence = (sig_sum == 0.0)

        self.rate_cache: list[dict[int, int]] = [{} for _ in range(self.N)]
        self.mse_cache: list[dict[int, np.ndarray]] = [{} for _ in range(self.N)]
        self.pkt_cache: list[dict[int, bytes]] = [{} for _ in range(self.N)]
        self.header: Optional[bytes] = None
        self.header_bytes: int = 0
        self.libflac_passes: int = 0
        self.total_overflow: int = 0

    def _clamp_k(self, k: np.ndarray) -> np.ndarray:
        k = np.minimum(np.maximum(k.astype(np.int32), 0), 2 * self.cap)
        if self.mono:
            k = k & ~1
        return k

    def _render_only(self, k: np.ndarray):
        k = self._clamp_k(k)
        return self.backend.render_frames(self.a, self.cap, k, self.b)

    def _meter_pass(self, k: np.ndarray, active: Optional[np.ndarray] = None):
        k = self._clamp_k(k)
        y, m, ov = self.backend.render_frames(self.a, self.cap, k, self.b)
        if active is not None:
            y[~active] = 0
        pcm = y.reshape(-1, 2)[:self.n, :1] if self.mono else y.reshape(-1, 2)[:self.n]
        pcm = np.ascontiguousarray(pcm)
        h, frames = packets(pcm, self.fs, self.b, 1)
        rates = np.fromiter(map(len, frames), dtype=np.int64, count=self.N)
        return rates, m, h, frames, ov

    def meter_single(self, k: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        k = self._clamp_k(k)
        unseen = np.array([int(k[j]) not in self.rate_cache[j] for j in range(self.N)], dtype=bool)
        if np.any(unseen):
            rates, m, h, frames, ov = self._meter_pass(k, active=unseen)
            self.header = h
            self.header_bytes = len(h)
            self.libflac_passes += 1
            self.total_overflow += ov
            for j in np.flatnonzero(unseen):
                kj = int(k[j])
                self.rate_cache[j][kj] = int(rates[j])
                self.mse_cache[j][kj] = m[j].copy()
                self.pkt_cache[j][kj] = frames[j]
        out_r = np.array([self.rate_cache[j][int(k[j])] for j in range(self.N)], dtype=np.int64)
        out_e = np.stack([self.mse_cache[j][int(k[j])] for j in range(self.N)], axis=0)
        return out_r, out_e

    def meter_matrix(self, opts: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        opts = np.stack([self._clamp_k(row) for row in opts], axis=0)
        opts.sort(axis=0)
        unique = np.vstack([np.ones(self.N, bool), np.diff(opts, axis=0) != 0])

        need = np.zeros_like(unique, dtype=bool)
        for i in range(opts.shape[0]):
            for j in range(self.N):
                if unique[i, j] and int(opts[i, j]) not in self.rate_cache[j]:
                    need[i, j] = True

        ii, jj = np.nonzero(need)
        if len(ii):
            rank = np.cumsum(need, axis=0)[ii, jj] - 1
            n_passes = int(rank.max()) + 1
            pending = np.zeros((n_passes, self.N), dtype=np.int32)
            pending[rank, jj] = opts[ii, jj]
            active = np.zeros((n_passes, self.N), dtype=bool)
            active[rank, jj] = True

            if self.workers > 1 and n_passes > 1:
                with ThreadPoolExecutor(self.workers) as pool:
                    results = list(pool.map(self._meter_pass, pending, active))
            else:
                results = [self._meter_pass(pending[p], active[p]) for p in range(n_passes)]

            for pos, (r, e, h, frames, ov) in enumerate(results):
                self.header = h
                self.header_bytes = len(h)
                self.libflac_passes += 1
                self.total_overflow += ov
                mask = rank == pos
                for j in jj[mask]:
                    kj = int(pending[pos, j])
                    self.rate_cache[j][kj] = int(r[j])
                    self.mse_cache[j][kj] = e[j].copy()
                    self.pkt_cache[j][kj] = frames[j]

        rates = np.zeros(opts.shape, dtype=np.int64)
        errors = np.zeros((*opts.shape, 4), dtype=np.float64)
        for i in range(opts.shape[0]):
            for j in range(self.N):
                if unique[i, j]:
                    kj = int(opts[i, j])
                    rates[i, j] = self.rate_cache[j][kj]
                    errors[i, j] = self.mse_cache[j][kj]
        return opts, unique, rates, errors

    def build_full_cached_grid(self) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        m_max = max(len(d) for d in self.rate_cache)
        opts = np.zeros((m_max, self.N), dtype=np.int32)
        mask = np.zeros((m_max, self.N), dtype=bool)
        rates = np.zeros((m_max, self.N), dtype=np.int64)
        errors = np.zeros((m_max, self.N, 4), dtype=np.float64)
        for j in range(self.N):
            ks = sorted(self.rate_cache[j].keys())
            for i, kj in enumerate(ks):
                opts[i, j] = kj
                mask[i, j] = True
                rates[i, j] = self.rate_cache[j][kj]
                errors[i, j] = self.mse_cache[j][kj]
        return opts, mask, rates, errors

    def assemble_selection(self, selected_k: np.ndarray) -> tuple[bytes, np.ndarray, list[int]]:
        selected_k = self._clamp_k(selected_k)
        y, _, _ = self._render_only(selected_k)
        pcm = y.reshape(-1, 2)[:self.n, :1] if self.mono else y.reshape(-1, 2)[:self.n]
        pcm = np.ascontiguousarray(pcm)
        frames = [self.pkt_cache[j][int(selected_k[j])] for j in range(self.N)]
        buf = assemble(pcm, self.b, self.header, frames)
        return buf, pcm, [len(f) for f in frames]

    def encode_selection_fresh(self, selected_k: np.ndarray) -> tuple[bytes, np.ndarray, list[int]]:
        """Encode final selected_k with a single real libFLAC -8 pass (used by GPU hybrid backends)."""
        selected_k = self._clamp_k(selected_k)
        y, _, _ = self._render_only(selected_k)
        pcm = y.reshape(-1, 2)[:self.n, :1] if self.mono else y.reshape(-1, 2)[:self.n]
        pcm = np.ascontiguousarray(pcm)
        h, frames = packets(pcm, self.fs, self.b, 1, block=2048)
        self.libflac_passes += 1
        buf = assemble(pcm, self.b, h, frames)
        return buf, pcm, [len(f) for f in frames]


def _encode_lossless_with_lengths(x: np.ndarray, fs: int, b: int, block: int = 4096) -> tuple[bytes, list[int], int]:
    h, frames = packets(x, fs, b, 1, block=block)
    buf = assemble(x, b, h, frames)
    return buf, [len(f) for f in frames], block


def _gap_rows(opts, selected, cap, bits, mono):
    """Probe low-index gaps only when a material share hits the lower edge."""
    floor = 2 if bits == 16 else 8
    low = np.min(np.where(opts > 0, opts, 2 * bits), axis=0)
    pressure = np.mean((selected == low) & (low > floor))
    if pressure < .03:
        return None
    # Two nearby scales for small gaps. Expand farther for sustained pressure.
    depth = 8 if pressure >= .08 else 2
    probes = np.arange(floor, floor + depth, 2 if mono else 1, dtype=np.int32)
    return np.minimum(probes[:, None], 2 * cap)


def _repair_bitrate_gap(table, opts, selected, ceiling):
    """Reprice real packets. Accept only joint improvements over the prior file."""
    rows = _gap_rows(opts, selected, table.cap, table.b, table.mono)
    if rows is None:
        return None
    j = np.arange(table.N)
    prior_size = table.header_bytes + sum(table.rate_cache[i][int(k)]
                                          for i, k in enumerate(selected))
    if prior_size > ceiling:
        return None
    table.meter_matrix(rows)
    grid, valid, rates, errors = table.build_full_cached_grid()
    prior = ((grid == selected) & valid).argmax(axis=0)
    old = errors[prior, j]
    sig = table.sig_f32d

    weights = (sig + 1e-7) ** (-.8)
    cost = (errors * weights).sum(axis=2)
    orig_cost = cost[prior, j].sum()
    active = table.sig > 1e-6
    active.ravel()[table.n // 512:] = False
    if not active.any() or orig_cost <= 0:
        return None

    def tails(err):
        snr = 10 * np.log10((table.sig[active] + 1e-18) / (err[active] + 1e-18))
        return np.percentile(snr, [1, 10])

    # 512 stereo pairs per group. The mean uses the same finite error
    # floor as the decoded-PCM metric, including exactly preserved groups.
    local = 10 * np.log10((table.sig + 1e-15) / (errors + 1e-15))
    penalty = ((140 - local.clip(-20, 140)) * active).sum(2) / active.sum()
    reference = penalty[prior, j].sum()
    baseline = tails(old)
    target = prior_size * table.fs / (125.0 * table.n)
    for mu in (0., .0625, .125, .1875, .25):
        # A single synthetic component passes an already weighted objective.
        obj = cost / orig_cost + mu * penalty
        choice, result = choose_lagrangian(
            rates, obj[:, :, None], sig[:, :1], table.n, table.fs,
            table.header_bytes, target, beta=0., mask=valid)
        new = errors[choice, j]
        weighted = cost[choice, j].sum()
        if (result['infeasible'] or result['total_bytes'] > prior_size
                or weighted >= orig_cost or new.sum() >= old.sum()
                or penalty[choice, j].sum() > reference
                or np.any(tails(new) < baseline)):
            continue
        result['cost'] = float(weighted)
        return grid[choice, j], result
    return None


def solve_snr_lagrangian(
    opts: np.ndarray,
    mask: np.ndarray,
    rates: np.ndarray,
    errors: np.ndarray,
    sig_f32d: np.ndarray,
    total_sig_norm: float,
    header_bytes: int,
    goal_db: float,
    beta: float = 0.8,
    max_bytes: Optional[int] = None,
) -> tuple[np.ndarray, dict]:
    """Scan lambda along the beta-weighted (default beta=0.8) distortion-rate frontier
    until whole-track exact unweighted full-band SNR reaches at least goal_db.

    Frame selection minimizes the energy-weighted objective `w_cost + lam * r_eff`
    (preserving quiet-segment headroom), while feasibility (`snr_db >= goal_db`) is
    verified against the exact unweighted whole-track squared error sum `e_sum`.
    """
    N = opts.shape[1]
    j_idx = np.arange(N)

    # Energy-weighted per-subblock distortion cost (beta = 0.8) for frontier traversal
    w = np.power(sig_f32d + 1e-7, -beta)
    w_cost = np.sum(errors * w[None, :, :], axis=2)
    w_cost = np.where(mask, w_cost, np.inf)

    # Exact unweighted whole-track error sum used for the outer full-band SNR constraint
    e_sum = np.sum(errors, axis=2)
    r_eff = np.where(mask, rates, 10**15)
    max_err = total_sig_norm * (10.0 ** (-(goal_db + 1e-4) / 10.0))

    def eval_lam(lam: float):
        c = np.argmin(w_cost + lam * r_eff, axis=0)
        tot_e = float(e_sum[c, j_idx].sum())
        tot_b = int(rates[c, j_idx].sum()) + int(header_bytes)
        return c, tot_e, tot_b

    c0, e0, b0 = eval_lam(0.0)
    if e0 > max_err:
        return opts[c0, j_idx], {
            "hit_goal": False,
            "capped": False,
            "total_bytes": b0,
            "snr_db": 10.0 * math.log10(total_sig_norm / max(e0, 1e-30)) if e0 > 0 else None,
            "lam": 0.0,
            "exact": (e0 == 0.0),
        }

    lo = 0.0
    hi = 1e-12
    best_c, best_e, best_b, best_lam = c0, e0, b0, 0.0
    while hi <= 1e14:
        c, e, b = eval_lam(hi)
        if e <= max_err:
            lo = hi
            if b <= best_b:
                best_c, best_e, best_b, best_lam = c, e, b, hi
            hi *= 2.0
        else:
            break

    for _ in range(56):
        mid = 0.5 * (lo + hi)
        c, e, b = eval_lam(mid)
        if e <= max_err:
            lo = mid
            if b < best_b or (b == best_b and e < best_e):
                best_c, best_e, best_b, best_lam = c, e, b, mid
        else:
            hi = mid

    for mult in (0.99, 0.999, 1.0, 1.001, 1.01, 1.05):
        c, e, b = eval_lam(lo * mult)
        if e <= max_err and (b < best_b or (b == best_b and e < best_e)):
            best_c, best_e, best_b, best_lam = c, e, b, lo * mult

    capped = False
    if max_bytes is not None and best_b > max_bytes:
        capped = True
        b_lo, b_hi = lo, max(hi, 1e-12)
        while b_hi <= 1e14:
            c, e, b = eval_lam(b_hi)
            if b <= max_bytes:
                break
            b_hi *= 2.0
        for _ in range(56):
            mid = 0.5 * (b_lo + b_hi)
            c, e, b = eval_lam(mid)
            if b > max_bytes:
                b_lo = mid
            else:
                b_hi = mid
        c, e, b = eval_lam(b_hi)
        best_c, best_e, best_b, best_lam = c, e, b, b_hi

    sel_k = opts[best_c, j_idx]
    est_snr = None if best_e == 0.0 else 10.0 * math.log10(total_sig_norm / best_e)
    return sel_k, {
        "hit_goal": (best_e <= max_err),
        "capped": capped,
        "total_bytes": best_b,
        "snr_db": est_snr,
        "lam": float(best_lam),
        "exact": (best_e == 0.0),
        "choice": best_c,
    }


def _recover_capped_snr(opts, mask, rates, errors, signal, total, header, goal, limit, prior):
    """Search measured CPU packets for a joint fit, retaining the baseline on failure.

    Each inner search prices bytes. The outer search prices unweighted error
    relative to weighted distortion and a soft local-SNR penalty. Discrete
    jumps can miss feasible points, so only a directly checked fit is accepted.
    """
    if not prior.get("capped") or prior["hit_goal"] or limit is None:
        return None
    budget = min(limit, prior["total_bytes"]) - header
    target = total * 10.0 ** (-(goal + 1e-4) / 10.0)
    active = signal > 1e-6
    if target <= 0 or budget <= 0 or not active.any():
        return None
    j = np.arange(opts.shape[1])
    old = prior["choice"]
    energy = errors.sum(axis=2)
    weighted = (errors * (signal + 1e-7) ** -0.8).sum(axis=2)
    ref = weighted[old, j].sum()
    if ref <= 0:
        return None
    local = 10 * np.log10((signal + 1e-21) / (errors + 1e-21))
    def quality(c):
        values = local[c, j][active]
        return np.r_[np.percentile(values, [1, 10]), np.minimum(values, 140).mean()]

    before = quality(old)
    penalty = (2 * np.maximum(before[0] + 1 - local, 0)
               + np.maximum(before[1] + 1 - local, 0)
               + 0.025 * (140 - np.minimum(local, 140)))
    protected = weighted / ref + 0.5 * (penalty * active).sum(axis=2) / active.sum()
    relative_error = energy / target
    if not np.isfinite(relative_error[mask]).all():
        return None

    def price(cost):
        low, high = 0.0, float(np.max(cost[mask])) + 1.0
        cost = np.where(mask, cost, np.inf)
        best = None
        for _ in range(46):
            mid = (low + high) / 2
            c = np.argmin(cost + rates * mid, axis=0)
            if rates[c, j].sum() <= budget:
                best, high = c, mid
            else:
                low = mid
        return best

    lo, hi = 0.0, 1.0
    candidate = None
    for step in range(11):
        mix = 1.0 if step == 0 else (lo + hi) / 2
        c = price((1 - mix) * protected + mix * relative_error)
        if c is None or energy[c, j].sum() > target:
            if step == 0:
                return None
            lo = mix
            continue
        hi = mix
        # Bound the trade-off against the original capped allocation.
        if weighted[c, j].sum() <= 1.10 * ref and np.all(quality(c) >= before - 1.0):
            candidate = c
    if candidate is None:
        return None
    c = candidate
    err = float(energy[c, j].sum())
    return opts[c, j], dict(choice=c, total_bytes=int(rates[c, j].sum()) + header,
                            snr_db=10 * math.log10(total / err) if err else None,
                            exact=err == 0, hit_goal=True, capped=False, recovered=True)



def _estimate_bias_for_snr(table: FrameRDTable, goal_db: float, beta: float = 0.8) -> float:
    b = table.b
    base = -np.log2(np.mean((table.sig.astype("d") + 1e-7) ** (-beta), axis=1))
    k_mid = 24.0 if b == 24 else 12.0
    base = base + (k_mid - float(np.median(base)))
    lo_k, hi_k = (8, 36) if b == 24 else (2, 20)

    rms_norm = math.sqrt(max(table.total_sig_norm / max(table.N * 4.0, 1.0), 1e-24))
    rms_db = 20.0 * math.log10(rms_norm)
    s_init = (b - 1) + (rms_db - goal_db + 10.79) / 6.02
    bias = float(np.clip(2.0 * s_init - k_mid, -24.0, 24.0))

    def eval_bias_snr(bv: float) -> float:
        k = np.clip(np.rint(base + bv).astype(np.int32), lo_k, hi_k)
        _, m, _ = table._render_only(k)
        e = float(m.sum())
        if e <= 0.0:
            return 150.0
        return 10.0 * math.log10(table.total_sig_norm / e)

    s0 = eval_bias_snr(bias)
    bias1 = float(np.clip(bias + (s0 - goal_db) / 3.01, -24.0, 24.0))
    if abs(bias1 - bias) < 0.25:
        return bias1
    s1 = eval_bias_snr(bias1)
    for _ in range(2):
        ds = s1 - s0
        db = bias1 - bias
        if abs(ds) < 1e-3 or abs(s1 - goal_db) < 0.5:
            break
        slope = ds / db
        slope = min(slope, -0.5) if slope < 0 else -3.01
        step = float(np.clip((goal_db - s1) / slope, -8.0, 8.0))
        bias2 = float(np.clip(bias1 + step, -24.0, 24.0))
        s2 = eval_bias_snr(bias2)
        bias, s0 = bias1, s1
        bias1, s1 = bias2, s2
    return bias1


def _build_initial_opts(table: FrameRDTable, bias: float, b: int) -> np.ndarray:
    base = -np.log2(np.mean((table.sig.astype("d") + 1e-7) ** (-0.8), axis=1))
    k_mid = 24.0 if b == 24 else 12.0
    base = base + (k_mid - float(np.median(base)))
    opts = build_options(base + bias, table.cap, b)
    if np.any((opts[-2] == 0) & (table.cap > 1)):
        k2 = np.minimum(2 * table.cap, 2).astype(np.int32)
        opts = np.vstack([opts, k2[None, :]])
    if table.mono:
        opts = opts & ~1
    return opts


def _gpu_calibrate_and_refine(
    table: FrameRDTable,
    opts: np.ndarray,
    unique: np.ndarray,
    est_rates: np.ndarray,
    gpu_mse: np.ndarray,
    *,
    goal_db: Optional[float] = None,
    bitrate: Optional[float] = None,
    max_bytes: Optional[int] = None,
    margin_frac: float = 0.12,
    max_per_frame: int = 3,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, dict]:
    """Single-pass real libFLAC -8 calibration + Top-K Lagrangian-margin sparse refinement.

    Returns (sel_kf, metered_mask, cal_rates_i64, sresf) with 100% of sel_kf already in table.pkt_cache.
    """
    M, N = opts.shape
    j_idx = np.arange(N)

    def _solve(cur_mask, cur_rates, hdr_bytes):
        if goal_db is not None:
            return solve_snr_lagrangian(
                opts, cur_mask, cur_rates, gpu_mse,
                table.sig_f32d, table.total_sig_norm, hdr_bytes,
                goal_db=goal_db, max_bytes=max_bytes,
            )
        c, res = choose_lagrangian(cur_rates, gpu_mse, table.sig_f32d, table.n, table.fs, hdr_bytes, bitrate, mask=cur_mask)
        res["choice"] = c
        res["hit_goal"] = not res["infeasible"]
        res["capped"] = False
        res["exact"] = bool(np.all(opts[c, j_idx] == 0))
        return opts[c, j_idx], res

    # 1. Initial solve on GPU table
    sel_k0, sres0 = _solve(unique, est_rates, 42)
    c0 = sres0["choice"]

    # 2. Single real libFLAC -8 pass on sel_k0 -> populates pkt_cache for all N frames
    r_real0, _ = table.meter_single(sel_k0)
    r_est0 = est_rates[c0, j_idx].astype(np.float64)

    # Per-frame + parity-aware calibration
    rho_j = np.clip(r_real0.astype(np.float64) / np.maximum(r_est0, 1.0), 0.65, 1.35)
    ms_mask0 = (sel_k0 & 1) == 1
    med_all = float(np.median(rho_j))
    med_ms = float(np.median(rho_j[ms_mask0])) if np.any(ms_mask0) else med_all
    med_lr = float(np.median(rho_j[~ms_mask0])) if np.any(~ms_mask0) else med_all
    ms_vs_lr = float(np.clip(med_ms / max(med_lr, 1e-6), 0.80, 1.25))

    cal_rates = np.empty_like(est_rates, dtype=np.float64)
    for i in range(M):
        row_is_ms = (opts[i] & 1) == 1
        parity_adj = np.where(row_is_ms == ms_mask0, 1.0, np.where(row_is_ms, ms_vs_lr, 1.0 / ms_vs_lr))
        cal_rates[i] = est_rates[i].astype(np.float64) * rho_j * parity_adj
    cal_rates[c0, j_idx] = r_real0.astype(np.float64)
    cal_rates_i64 = np.maximum(np.rint(cal_rates).astype(np.int64), 1)

    # 3. Calibrated solve -> pick up to max_per_frame closest runner-ups within Lagrangian margin
    sel_k1, sres1 = _solve(unique, cal_rates_i64, table.header_bytes)
    lam1 = float(sres1.get("lam", 0.0))
    c1 = sres1["choice"]

    w = np.power(table.sig_f32d + 1e-7, -0.8)
    w_cost = np.where(unique, np.sum(gpu_mse * w[None, :, :], axis=2), np.inf)
    J = w_cost + lam1 * np.where(unique, cal_rates_i64, 10**15)
    J_min = np.min(J, axis=0)
    dJ = J - J_min[None, :]
    win_r = cal_rates_i64[c1, j_idx]
    tol = max(lam1, 1e-18) * margin_frac * (cal_rates_i64 + win_r[None, :])

    cand_dJ = np.where(unique & (dJ <= tol), dJ, np.inf)
    cand_dJ[c0, j_idx] = np.inf
    uncached_win = c1 != c0
    cand_dJ[c1[uncached_win], j_idx[uncached_win]] = -1.0

    k_cap = min(max_per_frame, M)
    order = np.argsort(cand_dJ, axis=0)[:k_cap]
    pending_list, active_list, chosen_rows = [], [], []
    for p in range(k_cap):
        ri = order[p]
        act = np.isfinite(cand_dJ[ri, j_idx])
        if np.any(act):
            pending_list.append(opts[ri, j_idx].astype(np.int32))
            active_list.append(act)
            chosen_rows.append(ri)

    if pending_list:
        if table.workers > 1 and len(pending_list) > 1:
            with ThreadPoolExecutor(min(table.workers, len(pending_list))) as pool:
                results = list(pool.map(table._meter_pass, pending_list, active_list))
        else:
            results = [table._meter_pass(pending_list[p], active_list[p]) for p in range(len(pending_list))]
        for pos, (r, e, h, frames, ov) in enumerate(results):
            table.header = h
            table.header_bytes = len(h)
            table.libflac_passes += 1
            table.total_overflow += ov
            act = active_list[pos]
            ri = chosen_rows[pos]
            for j in np.flatnonzero(act):
                kj = int(pending_list[pos][j])
                table.rate_cache[j][kj] = int(r[j])
                table.mse_cache[j][kj] = e[j].copy()
                table.pkt_cache[j][kj] = frames[j]
                cal_rates_i64[int(ri[j]), j] = int(r[j])

    # 4. Final solve strictly over exact CPU-metered candidates -> 100% cache hit, zero extra libFLAC pass!
    metered_mask = np.zeros_like(unique, dtype=bool)
    metered_mask[c0, j_idx] = True
    for pos, act in enumerate(active_list):
        ri = chosen_rows[pos]
        metered_mask[ri[act], j_idx[act]] = True

    sel_kf, sresf = _solve(metered_mask, cal_rates_i64, table.header_bytes)
    if goal_db is not None and sresf.get("capped"):
        # The sparse GPU table contains estimates for unmeasured rows.
        # Rebuild the search grid exclusively from real packets and PCM errors.
        grid, valid, sizes, mse = table.build_full_cached_grid()
        match = valid & (grid == sel_kf[None, :])
        if np.all(match.any(axis=0)):
            prior = dict(sresf, choice=match.argmax(axis=0))
            fit = _recover_capped_snr(
                grid, valid, sizes, mse, table.sig_f32d, table.total_sig_norm,
                table.header_bytes, goal_db, max_bytes, prior,
            )
            if fit is not None:
                sel_kf, sresf = fit
                sresf["choice"] = (metered_mask & (opts == sel_kf[None, :])).argmax(axis=0)
    return sel_kf, metered_mask, cal_rates_i64, sresf


def encode_v11(
    x: np.ndarray,
    fs: int,
    b: int,
    *,
    bitrate: Optional[float] = None,
    snr: Optional[float] = None,
    max_bitrate: Optional[float] = None,
    workers: int = 8,
    backend_name: str = "auto",
    device: int = 0,
    batch: bool = False,
    gpu_refine: bool = True,
    trace: Optional[list] = None,
) -> tuple[bytes, dict]:
    """Unified v1.1 encoder supporting deterministic CPU and Vulkan/OpenCL GPU hybrid estimation."""
    if fs not in SUPPORTED_RATES:
        raise ValueError("Expected 44100, 48000 or 96000 Hz PCM")
    if b not in (16, 24) or x.ndim != 2 or x.shape[1] not in (1, 2):
        raise ValueError("Expected mono or stereo 16/24-bit PCM")
    if not 1 <= workers <= 16:
        raise ValueError("Workers must be 1..16")

    n = len(x)
    dur_s = n / fs
    factor = fs / 125.0 / n
    backend = create_backend(backend_name, device=device, duration_s=dur_s, batch=batch)

    if not np.any(x):
        buf, flens, bsz = _encode_lossless_with_lengths(x, fs, b, block=4096)
        return buf, dict(
            reason="lossless_silence",
            probes=0,
            libflac_passes=1,
            backend=backend.name,
            device_name=backend.device_name,
            capped_by_max_bitrate=False,
            frame_lengths=flens,
            block_size=bsz,
        )

    # --- MODE 1: FIXED --bitrate ---
    if bitrate is not None:
        budget = round(bitrate * 125.0 * n / fs)
        if budget <= 0:
            raise BudgetError("Budget rounds to zero bytes")

        # GPU hybrid path for --bitrate (falls back to exact CPU only if budget verification requires it)
        if backend.is_gpu:
            table = FrameRDTable(x, fs, b, backend, workers=workers)
            # Estimate center bias via 2 quick GPU dispatches (1 row each) or full wide window
            base = -np.log2(np.mean((table.sig.astype("d") + 1e-7) ** (-0.8), axis=1))
            k_mid = 24.0 if b == 24 else 12.0
            base = base + (k_mid - float(np.median(base)))
            lo_k, hi_k = (8, 36) if b == 24 else (2, 20)
            span = 5 if b == 24 else 3
            k_p0 = np.minimum(np.clip(np.rint(base).astype(np.int32), lo_k, hi_k), 2 * table.cap)
            k_p1 = np.minimum(np.clip(np.rint(base + span).astype(np.int32), lo_k, hi_k), 2 * table.cap)
            k_p2 = np.minimum(np.clip(np.rint(base - span).astype(np.int32), lo_k, hi_k), 2 * table.cap)
            pil_opts = np.stack([k_p0, k_p1, k_p2], axis=0)
            if table.mono:
                pil_opts = pil_opts & ~1
            pil_r, _ = backend.estimate_rd_matrix(table.a, table.cap, pil_opts, b, is_mono=table.mono)
            r0 = (int(pil_r[0].sum()) + 42) * factor
            r1 = (int(pil_r[1].sum()) + 42) * factor
            r2 = (int(pil_r[2].sum()) + 42) * factor
            slope = max((r0 - r1) / span, (r2 - r0) / span, fs / 4000.0)
            bias = float(np.clip((r0 - bitrate) / slope, -18.0, 18.0))
            opts = _build_initial_opts(table, bias, b)
            opts.sort(axis=0)
            unique = np.vstack([np.ones(table.N, bool), np.diff(opts, axis=0) != 0])
            est_rates, gpu_mse = backend.estimate_rd_matrix(table.a, table.cap, opts, b, is_mono=table.mono)

            # Check if lossless fits
            est_raw_bytes = int(est_rates[0].sum()) + 42
            if est_raw_bytes <= budget * 1.03:
                raw4096, fl4096, _ = _encode_lossless_with_lengths(x, fs, b, block=4096)
                if len(raw4096) <= budget:
                    return raw4096, dict(
                        reason="lossless_in_budget", probes=1, libflac_passes=1,
                        backend=backend.name, device_name=backend.device_name,
                        capped_by_max_bitrate=False, frame_lengths=fl4096, block_size=4096,
                    )

            if gpu_refine:
                sel_kf, _, _, res_f = _gpu_calibrate_and_refine(
                    table, opts, unique, est_rates, gpu_mse, bitrate=bitrate,
                )
                retry = _repair_bitrate_gap(table, opts, sel_kf, budget)
                if retry is not None:
                    sel_kf, res_f = retry
                buf, _, flens = table.assemble_selection(sel_kf)
            else:
                choice, res = choose_lagrangian(est_rates, gpu_mse, table.sig_f32d, n, fs, 42, bitrate, mask=unique)
                sel_k = opts[choice, np.arange(table.N)]
                buf, _, flens = table.encode_selection_fresh(sel_k)
                if len(buf) > budget:
                    scale_fix = (len(buf) / max(res["total_bytes"], 1)) * 1.006
                    scaled_rates = np.rint(est_rates * scale_fix).astype(np.int64)
                    choice2, _ = choose_lagrangian(scaled_rates, gpu_mse, table.sig_f32d, n, fs, 42, bitrate, mask=unique)
                    sel_k2 = opts[choice2, np.arange(table.N)]
                    buf2, _, flens2 = table.encode_selection_fresh(sel_k2)
                    if len(buf2) < len(buf):
                        buf, flens = buf2, flens2

            if len(buf) <= budget:
                if trace is not None:
                    trace.append(dict(budget=budget, bytes=len(buf), backend=backend.name, gpu_refine=gpu_refine))
                return buf, dict(
                    reason="flatflac_gpu_refined" if gpu_refine else "flatflac_gpu",
                    probes=1, libflac_passes=table.libflac_passes,
                    backend=backend.name, device_name=backend.device_name,
                    gpu_refine=gpu_refine,
                    capped_by_max_bitrate=False, frame_lengths=flens, block_size=2048,
                )
            # Tight budget edge: fall through to deterministic CPU exact metering!
            backend = CpuRdBackend("rust")

        # Deterministic CPU path (exact v1.0.0 parity on stereo!)
        raw4096, fl4096, _ = _encode_lossless_with_lengths(x, fs, b, block=4096)
        if budget >= len(raw4096):
            raw2048, fl2048, _ = _encode_lossless_with_lengths(x, fs, b, block=2048)
            if len(raw2048) < len(raw4096):
                best_raw, best_fl, best_bs = raw2048, fl2048, 2048
            else:
                best_raw, best_fl, best_bs = raw4096, fl4096, 4096
            if trace is not None:
                trace.append(dict(budget=budget, bytes=len(best_raw)))
            return best_raw, dict(
                reason="lossless_in_budget", probes=1, libflac_passes=2,
                backend=backend.name, device_name=backend.device_name,
                capped_by_max_bitrate=False, frame_lengths=best_fl, block_size=best_bs,
            )

        table = FrameRDTable(x, fs, b, backend, workers=workers)

        def pilot(k):
            r, _ = table.meter_single(k)
            return (int(r.sum()) + table.header_bytes) * factor

        opts, calls, bias = propose(table.sig, table.cap, b, fs, bitrate, pilot)
        opts, unique, rates, errors = table.meter_matrix(opts)
        choice, res = choose_lagrangian(rates, errors, table.sig_f32d, n, fs, table.header_bytes, bitrate, mask=unique)
        selected = opts[choice, np.arange(table.N)]

        reason = "flatflac"
        holes = (opts[-2] == 0) & (table.cap > 1)
        hit = holes & (selected > 2)
        if hit.any() and not res["infeasible"]:
            res_budget = res["total_bytes"]
            k2 = np.minimum(2 * table.cap, 2).astype(np.int32)
            if table.mono:
                k2 = k2 & ~1
            r2, e2 = table.meter_single(k2)
            kk = np.vstack([opts, k2[None, :]])
            rr = np.vstack([rates, r2[None, :]])
            ee = np.concatenate([errors, e2[None, :, :]], axis=0)
            valid = np.vstack([unique, ~np.any(opts == k2[None, :], axis=0)[None, :]])
            c2, new_res = choose_lagrangian(rr, ee, table.sig_f32d, n, fs, table.header_bytes, res_budget * factor, mask=valid)
            old_e = errors[choice, np.arange(table.N)]
            new_e = ee[c2, np.arange(table.N)]
            active = table.sig.ravel() > 1e-6
            active[n // 512:] = False

            def tail_p01(err_arr):
                if not active.any():
                    return 0.0
                return float(np.percentile(10.0 * np.log10((table.sig.ravel()[active] + 1e-18) / (err_arr.ravel()[active] + 1e-18)), 1))

            if (new_res["total_bytes"] <= res_budget and new_res["cost"] < res["cost"]
                    and new_e.sum() <= old_e.sum() and tail_p01(new_e) >= tail_p01(old_e)):
                selected = kk[c2, np.arange(table.N)]
                res = new_res
                reason = "rescued"

        if not res['infeasible'] and not res.get('exact'):
            retry = _repair_bitrate_gap(table, opts, selected, budget)
            if retry is not None:
                selected, res = retry
                reason = 'rescued'

        orig2048_bytes = table.header_bytes + sum(table.rate_cache[j][0] for j in range(table.N))
        if res["total_bytes"] >= min(len(raw4096), orig2048_bytes):
            if len(raw4096) <= orig2048_bytes:
                buf, flens, bsz = raw4096, fl4096, 4096
            else:
                buf, _, flens = table.assemble_selection(np.zeros(table.N, np.int32))
                bsz = 2048
            reason = "smaller_lossless"
        else:
            buf, _, flens = table.assemble_selection(selected)
            bsz = 2048

        if trace is not None:
            trace.append(dict(budget=budget, bytes=len(buf)))
        if len(buf) > budget:
            raise BudgetError(
                f"Budget {budget} bytes infeasible in this search. Smallest tried {len(buf)} bytes ({len(buf)*factor:.5f} kbps)"
            )
        return buf, dict(
            reason=reason, probes=1, libflac_passes=table.libflac_passes + 1,
            backend=backend.name, device_name=backend.device_name,
            capped_by_max_bitrate=False, frame_lengths=flens, block_size=bsz,
        )

    # --- MODE 2: FAST DIRECT-LAMBDA --snr / --auto (CPU or GPU Hybrid + optional --max-bitrate) ---
    assert snr is not None
    max_bytes = round(max_bitrate * 125.0 * n / fs) if max_bitrate is not None else None
    if max_bytes is not None and max_bytes <= 0:
        raise BudgetError("--max-bitrate rounds to zero bytes")

    table = FrameRDTable(x, fs, b, backend, workers=workers)
    bias = _estimate_bias_for_snr(table, snr)
    opts = _build_initial_opts(table, bias, b)

    if backend.is_gpu:
        opts.sort(axis=0)
        unique = np.vstack([np.ones(table.N, bool), np.diff(opts, axis=0) != 0])
        est_rates, gpu_mse = backend.estimate_rd_matrix(table.a, table.cap, opts, b, is_mono=table.mono)
        if gpu_refine:
            sel_kf, _, _, sres = _gpu_calibrate_and_refine(
                table, opts, unique, est_rates, gpu_mse,
                goal_db=snr, max_bytes=max_bytes,
            )
            if max_bytes is not None:
                over = sres["total_bytes"] > max_bytes
                if over or sres.get("capped"):
                    q = extra(opts, unique, sel_kf, table.cap, table.mono)
                    if over:
                        top = np.max(np.where(unique & (opts < 2 * table.cap), opts, 0), axis=0)
                        step = 2 if table.mono else 1
                        q = np.stack([np.minimum(top+i*step, 2*table.cap) for i in range(5)]
                                     + [2*table.cap, np.zeros_like(table.cap)])
                    if q is not None:
                        table.meter_matrix(q)
                    grid, valid, sizes, mse = table.build_full_cached_grid()
                    if over:
                        sel_kf, sres = solve_snr_lagrangian(
                            grid, valid, sizes, mse, table.sig_f32d, table.total_sig_norm,
                            table.header_bytes, snr, max_bytes=max_bytes)
                        if sres["total_bytes"] > max_bytes:
                            raise BudgetError("No measured allocation fits the bitrate ceiling")
                    if sres.get("capped"):
                        retry = improve(grid, valid, sizes, mse, table.sig_f32d, table.total_sig_norm,
                                        table.header_bytes, snr, sel_kf, table.mono)
                        if retry and retry[1]["total_bytes"] <= min(max_bytes, sres["total_bytes"]):
                            sel_kf, sres = retry
                            sres["partial"] = sres["capped"]
                            sres["recovered"] = sres["hit_goal"]
            buf, _, flens = table.assemble_selection(sel_kf)
            if trace is not None:
                trace.append(dict(
                    probe=1, bytes=len(buf), kbps=round(len(buf) * factor, 3),
                    snr_db=round(sres["snr_db"], 4) if sres["snr_db"] is not None else None,
                    pass_snr=bool(sres["hit_goal"]), backend=backend.name, gpu_refine=True,
                ))
        else:
            sel_k, sres = solve_snr_lagrangian(
                opts, unique, est_rates, gpu_mse,
                table.sig_f32d, table.total_sig_norm, 42,
                goal_db=snr, max_bytes=max_bytes,
            )
            if trace is not None:
                trace.append(dict(
                    probe=1, bytes=sres["total_bytes"], kbps=round(sres["total_bytes"] * factor, 3),
                    snr_db=round(sres["snr_db"], 4) if sres["snr_db"] is not None else None,
                    pass_snr=bool(sres["hit_goal"]), backend=backend.name, gpu_refine=False,
                ))
            buf, _, flens = table.encode_selection_fresh(sel_k)
            if max_bytes is not None and len(buf) > max_bytes:
                scale_fix = (len(buf) / max(sres["total_bytes"], 1)) * 1.006
                sel_k2, sres2 = solve_snr_lagrangian(
                    opts, unique, np.rint(est_rates * scale_fix).astype(np.int64), gpu_mse,
                    table.sig_f32d, table.total_sig_norm, 42,
                    goal_db=snr, max_bytes=max_bytes,
                )
                buf, _, flens = table.encode_selection_fresh(sel_k2)
                sres = sres2

        if max_bytes is not None and len(buf) > max_bytes:
            raise BudgetError(
                f"--max-bitrate budget {max_bytes} bytes infeasible. Smallest tried {len(buf)} bytes ({len(buf)*factor:.5f} kbps)"
            )

        est_raw = int(est_rates[0].sum()) + 42
        bsz = 2048
        reason = (
            "partial_snr_capped" if sres.get("partial") else
            "snr_recovered" if sres.get("recovered") else
            "max_bitrate_capped" if sres.get("capped")
            else ("lossless" if sres["exact"] else ("flatflac_gpu_refined" if gpu_refine else "flatflac_gpu"))
        )
        if sres["exact"] or len(buf) >= est_raw * 0.96:
            raw4096, fl4096, _ = _encode_lossless_with_lengths(x, fs, b, block=4096)
            if len(raw4096) <= len(buf):
                buf, flens, bsz = raw4096, fl4096, 4096
                reason = "lossless" if sres["exact"] else "smaller_lossless"
        return buf, dict(
            reason=reason, probes=1, libflac_passes=table.libflac_passes,
            backend=backend.name, device_name=backend.device_name,
            gpu_refine=gpu_refine,
            capped_by_max_bitrate=bool(sres.get("capped")),
            frame_lengths=flens, block_size=bsz,
        )

    # Deterministic CPU fast direct-lambda path
    table.meter_matrix(opts)
    probes_count = 1
    for _expand in range(3):
        full_opts, full_mask, full_rates, full_errors = table.build_full_cached_grid()
        sel_k, sres = solve_snr_lagrangian(
            full_opts, full_mask, full_rates, full_errors,
            table.sig_f32d, table.total_sig_norm, table.header_bytes,
            goal_db=snr, max_bytes=max_bytes,
        )
        if trace is not None:
            trace.append(dict(
                probe=probes_count, bytes=sres["total_bytes"], kbps=round(sres["total_bytes"] * factor, 3),
                snr_db=round(sres["snr_db"], 4) if sres["snr_db"] is not None else None,
                pass_snr=bool(sres["hit_goal"]), libflac_passes=table.libflac_passes,
            ))

        k_max_global = 36 if b == 24 else 20
        k_min_nz = 8 if b == 24 else 2
        hi_hit = np.zeros(table.N, dtype=bool)
        lo_hit = np.zeros(table.N, dtype=bool)
        next_hi = np.zeros(table.N, dtype=np.int32)
        next_lo = np.zeros(table.N, dtype=np.int32)
        for j in range(table.N):
            ks = sorted(table.rate_cache[j].keys())
            kj = int(sel_k[j])
            cap2 = int(2 * table.cap[j])
            if kj == ks[-1] and kj < min(cap2, k_max_global):
                hi_hit[j] = True
                next_hi[j] = min(cap2, k_max_global, kj + 2)
            nz = [v for v in ks if v > 0]
            if nz and kj == nz[0] and kj > k_min_nz:
                lo_hit[j] = True
                next_lo[j] = max(k_min_nz, kj - 2)
            elif kj == 0 and nz and nz[0] > k_min_nz:
                lo_hit[j] = True
                next_lo[j] = max(k_min_nz, nz[0] - 2)

        extra_rows = []
        if hi_hit.mean() > 0.08:
            extra_rows.append(np.where(hi_hit, next_hi, sel_k))
            extra_rows.append(np.where(hi_hit, np.minimum(next_hi + 1, np.minimum(2 * table.cap, k_max_global)), sel_k))
        if lo_hit.mean() > 0.08:
            extra_rows.append(np.where(lo_hit, next_lo, sel_k))
            extra_rows.append(np.where(lo_hit, np.maximum(next_lo - 1, 0), sel_k))
        if not extra_rows:
            break
        table.meter_matrix(np.stack(extra_rows, axis=0))
        probes_count += 1

    recovered = _recover_capped_snr(
        full_opts, full_mask, full_rates, full_errors, table.sig_f32d,
        table.total_sig_norm, table.header_bytes, snr, max_bytes, sres,
    )
    if recovered is not None:
        sel_k, sres = recovered
        if trace is not None:
            trace.append(dict(probe=probes_count, bytes=sres["total_bytes"],
                              kbps=round(sres["total_bytes"] * factor, 3),
                              snr_db=sres["snr_db"], pass_snr=True,
                              libflac_passes=table.libflac_passes, recovered=True))

    if recovered is None and sres.get("capped") and max_bytes is not None:
        q = extra(full_opts, full_mask, sel_k, table.cap, table.mono)
        if q is not None:
            table.meter_matrix(q)
            full_opts, full_mask, full_rates, full_errors = table.build_full_cached_grid()
        retry = improve(full_opts, full_mask, full_rates, full_errors, table.sig_f32d,
                        table.total_sig_norm, table.header_bytes, snr, sel_k, table.mono)
        if retry and retry[1]["total_bytes"] <= min(max_bytes, sres["total_bytes"]):
            sel_k, sres = retry
            sres["partial"] = sres["capped"]
            sres["recovered"] = sres["hit_goal"]

    orig2048_bytes = table.header_bytes + sum(table.rate_cache[j][0] for j in range(table.N))
    reason = "max_bitrate_capped" if sres.get("capped") else "flatflac"
    if recovered is not None or sres.get("recovered"):
        reason = "snr_recovered"
    if sres.get("partial"):
        reason = "partial_snr_capped"
    if sres["exact"] or sres["total_bytes"] >= orig2048_bytes * 0.96:
        raw4096, fl4096, _ = _encode_lossless_with_lengths(x, fs, b, block=4096)
        if sres["exact"] or sres["total_bytes"] >= len(raw4096):
            if len(raw4096) <= orig2048_bytes:
                buf, flens, bsz = raw4096, fl4096, 4096
            else:
                buf, _, flens = table.assemble_selection(np.zeros(table.N, np.int32))
                bsz = 2048
            reason = "lossless" if sres["exact"] else "smaller_lossless"
            return buf, dict(
                reason=reason, probes=probes_count, libflac_passes=table.libflac_passes + 1,
                backend=backend.name, device_name=backend.device_name,
                capped_by_max_bitrate=bool(sres.get("capped")),
                frame_lengths=flens, block_size=bsz,
            )

    buf, _, flens = table.assemble_selection(sel_k)
    if max_bytes is not None and len(buf) > max_bytes:
        raise BudgetError(
            f"--max-bitrate budget {max_bytes} bytes infeasible. Smallest tried {len(buf)} bytes ({len(buf)*factor:.5f} kbps)"
        )
    return buf, dict(
        reason=reason, probes=probes_count, libflac_passes=table.libflac_passes,
        backend=backend.name, device_name=backend.device_name,
        capped_by_max_bitrate=bool(sres.get("capped")),
        frame_lengths=flens, block_size=2048,
    )
