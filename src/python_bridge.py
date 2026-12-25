"""CPU implementation using NumPy. No FlatFLAC native extensions."""
import numpy as np
from src.flat_lattice import setup_frames, render_frames

CHUNK = 128


def setup(x, b):
    if b not in (16, 24) or x.dtype != np.int32 or x.shape != (len(x), 2) or not 0 < len(x) < 2**30:
        raise ValueError("Invalid PCM shape or bit depth")
    scale = 1 << (b - 1)
    if x.min() < -scale or x.max() >= scale:
        raise ValueError("PCM outside declared range")
    a = np.pad(x, ((0, -len(x) % 2048), (0, 0))).reshape(-1, 2048, 2)
    cap = np.empty(len(a), dtype=np.int32)
    sig = np.empty((len(a), 4), dtype=np.float64)
    for start in range(0, len(a), CHUNK):
        sl = slice(start, start + CHUNK)
        _, limit, tolerance, rms = setup_frames(a[sl].reshape(-1, 2), b)
        # Same symmetric headroom constraint as flatflac_cap in stats_kernel.c.
        peak = np.abs(a[sl].reshape(-1, 4, 512, 2)).max(axis=2)
        room = (scale - peak + tolerance * scale).min(axis=(1, 2))
        cap[sl] = np.minimum(limit, np.floor(np.log2(room)))
        sig[sl] = (rms * rms).mean(axis=2)
    return a, cap, sig


def render(a, cap, k, b):
    k = np.asarray(k, dtype=np.int32)
    if k.shape != cap.shape or a.shape != (len(cap), 2048, 2) or b not in (16, 24):
        raise ValueError("Invalid candidate table")
    result = np.empty_like(a)
    mse = np.empty((len(a), 4), dtype=np.float64)
    overflows = 0
    for start in range(0, len(a), CHUNK):
        sl = slice(start, start + CHUNK)
        y, count = render_frames(a[sl], cap[sl], k[sl], b)
        error = (y.astype(np.float64) - a[sl]) / (1 << (b - 1))
        mse[sl] = np.square(error).reshape(-1, 4, 1024).mean(axis=2)
        result[sl] = y
        overflows += count
    return result, mse, overflows


# The common encoder uses this entry point for CPU rendering.
rust_render = render
