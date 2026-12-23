"""Zero-SDK Vulkan 1.1 Compute Hybrid R-D Estimator backend (loads precompiled embedded SPIR-V)."""
from __future__ import annotations

import ctypes as ct
import os
import threading
from functools import lru_cache
from pathlib import Path
import numpy as np


@lru_cache(maxsize=1)
def _load_vk_lib():
    ext = "dll" if os.name == "nt" else "so"
    p = Path(__file__).resolve().parents[1] / "bin" / f"flatflac_vk.{ext}"
    if not p.exists():
        return None
    lib = ct.CDLL(str(p))
    vp = ct.c_void_p
    i32 = ct.c_int32
    sz = ct.c_size_t
    lib.vk_create_ctx.argtypes = [i32, vp, sz, ct.c_char_p, i32]
    lib.vk_create_ctx.restype = vp
    lib.vk_estimate_rd.argtypes = [vp, vp, vp, vp, i32, i32, i32, i32, vp, vp]
    lib.vk_estimate_rd.restype = i32
    lib.vk_destroy_ctx.argtypes = [vp]
    lib.vk_destroy_ctx.restype = None
    return lib


class VulkanRdContext:
    """Persistent Vulkan 1.1 compute context + precompiled SPIR-V pipeline (reused across tracks)."""

    def __init__(self, device_index: int = 0):
        lib = _load_vk_lib()
        if lib is None:
            raise RuntimeError("flatflac_vk native library not found")
        spv_path = Path(__file__).resolve().parent / "kernels" / "flatflac_rd.spv"
        if not spv_path.exists():
            raise RuntimeError(f"Precompiled SPIR-V shader not found: {spv_path}")
        spv_bytes = spv_path.read_bytes()
        if len(spv_bytes) < 20 or len(spv_bytes) % 4 != 0:
            raise RuntimeError("Invalid SPIR-V binary")
        self._spv_buf = (ct.c_ubyte * len(spv_bytes)).from_buffer_copy(spv_bytes)
        name_buf = ct.create_string_buffer(256)
        ctx = lib.vk_create_ctx(device_index, ct.byref(self._spv_buf), len(spv_bytes), name_buf, 256)
        if not ctx:
            raise RuntimeError(f"Failed to initialize Vulkan Compute device {device_index}")
        self.lib = lib
        self.ctx = ctx
        self.device_name = name_buf.value.decode("utf-8", errors="replace").strip()
        self._lock = threading.Lock()

    def estimate_rd_matrix(
        self,
        a: np.ndarray,
        cap: np.ndarray,
        opts: np.ndarray,
        bits: int,
        is_mono: bool = False,
    ) -> tuple[np.ndarray, np.ndarray]:
        a = np.ascontiguousarray(a, dtype=np.int32)
        cap = np.ascontiguousarray(cap, dtype=np.int32)
        opts = np.ascontiguousarray(opts, dtype=np.int32)
        M, N = opts.shape
        out_u32 = np.empty((M, N), dtype=np.uint32)
        out_mse_u64 = np.empty((M, N, 4), dtype=np.uint64)
        with self._lock:
            rc = self.lib.vk_estimate_rd(
                self.ctx,
                a.ctypes.data, cap.ctypes.data, opts.ctypes.data,
                N, M, bits, 1 if is_mono else 0,
                out_u32.ctypes.data, out_mse_u64.ctypes.data,
            )
        if rc != 0:
            raise RuntimeError(f"vk_estimate_rd failed with code {rc}")
        scale = float(1 << (bits - 1))
        out_mse = out_mse_u64.astype(np.float64) / (1024.0 * scale * scale)
        return out_u32.astype(np.int64), out_mse

    def close(self):
        if getattr(self, "ctx", None):
            self.lib.vk_destroy_ctx(self.ctx)
            self.ctx = None

    def __del__(self):
        self.close()


_VK_CACHE: dict[int, VulkanRdContext] = {}


def get_vulkan_context(device_index: int = 0) -> VulkanRdContext:
    if device_index not in _VK_CACHE:
        _VK_CACHE[device_index] = VulkanRdContext(device_index)
    return _VK_CACHE[device_index]
