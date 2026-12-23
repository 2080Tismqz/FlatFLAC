"""Zero-dependency ctypes OpenCL 1.2+ Hybrid R-D Estimator backend (Windows OpenCL.dll / Linux libOpenCL.so.1)."""
from __future__ import annotations

import ctypes as ct
import os
import threading
from functools import lru_cache
from pathlib import Path
from typing import Optional
import numpy as np

CL_DEVICE_TYPE_GPU = 1 << 2
CL_DEVICE_TYPE_ALL = 0xFFFFFFFF
CL_PLATFORM_NAME = 0x0902
CL_DEVICE_NAME = 0x102B
CL_DEVICE_MAX_COMPUTE_UNITS = 0x1002
CL_MEM_READ_ONLY = 1 << 2
CL_MEM_WRITE_ONLY = 1 << 1
CL_MEM_COPY_HOST_PTR = 1 << 5
CL_PROGRAM_BUILD_LOG = 0x1183


@lru_cache(maxsize=1)
def _load_opencl():
    names = ["OpenCL.dll"] if os.name == "nt" else ["libOpenCL.so.1", "libOpenCL.so"]
    lib = None
    for n in names:
        try:
            lib = ct.WinDLL(n) if os.name == "nt" else ct.CDLL(n)
            break
        except OSError:
            continue
    if lib is None:
        return None

    vp = ct.c_void_p
    u32 = ct.c_uint32
    u64 = ct.c_uint64
    i32 = ct.c_int32
    sz = ct.c_size_t
    p_i32 = ct.POINTER(i32)
    p_u32 = ct.POINTER(u32)
    p_sz = ct.POINTER(sz)
    p_vp = ct.POINTER(vp)

    lib.clGetPlatformIDs.argtypes = [u32, p_vp, p_u32]
    lib.clGetPlatformIDs.restype = i32
    lib.clGetPlatformInfo.argtypes = [vp, u32, sz, vp, p_sz]
    lib.clGetPlatformInfo.restype = i32
    lib.clGetDeviceIDs.argtypes = [vp, u64, u32, p_vp, p_u32]
    lib.clGetDeviceIDs.restype = i32
    lib.clGetDeviceInfo.argtypes = [vp, u32, sz, vp, p_sz]
    lib.clGetDeviceInfo.restype = i32
    lib.clCreateContext.argtypes = [vp, u32, p_vp, vp, vp, p_i32]
    lib.clCreateContext.restype = vp
    lib.clCreateCommandQueue.argtypes = [vp, vp, u64, p_i32]
    lib.clCreateCommandQueue.restype = vp
    lib.clCreateProgramWithSource.argtypes = [vp, u32, ct.POINTER(ct.c_char_p), p_sz, p_i32]
    lib.clCreateProgramWithSource.restype = vp
    lib.clBuildProgram.argtypes = [vp, u32, p_vp, ct.c_char_p, vp, vp]
    lib.clBuildProgram.restype = i32
    lib.clGetProgramBuildInfo.argtypes = [vp, vp, u32, sz, vp, p_sz]
    lib.clGetProgramBuildInfo.restype = i32
    lib.clCreateKernel.argtypes = [vp, ct.c_char_p, p_i32]
    lib.clCreateKernel.restype = vp
    lib.clCreateBuffer.argtypes = [vp, u64, sz, vp, p_i32]
    lib.clCreateBuffer.restype = vp
    lib.clSetKernelArg.argtypes = [vp, u32, sz, vp]
    lib.clSetKernelArg.restype = i32
    lib.clEnqueueNDRangeKernel.argtypes = [vp, vp, u32, p_sz, p_sz, p_sz, u32, p_vp, p_vp]
    lib.clEnqueueNDRangeKernel.restype = i32
    lib.clEnqueueReadBuffer.argtypes = [vp, vp, u32, sz, sz, vp, u32, p_vp, p_vp]
    lib.clEnqueueReadBuffer.restype = i32
    lib.clFinish.argtypes = [vp]
    lib.clFinish.restype = i32
    lib.clReleaseMemObject.argtypes = [vp]
    lib.clReleaseMemObject.restype = i32
    return lib


def list_opencl_devices() -> list[dict]:
    lib = _load_opencl()
    if lib is None:
        return []
    n_plat = ct.c_uint32(0)
    if lib.clGetPlatformIDs(0, None, ct.byref(n_plat)) != 0 or n_plat.value == 0:
        return []
    plats = (ct.c_void_p * n_plat.value)()
    lib.clGetPlatformIDs(n_plat.value, plats, None)
    out = []
    buf = ct.create_string_buffer(256)
    for pi in range(n_plat.value):
        lib.clGetPlatformInfo(plats[pi], CL_PLATFORM_NAME, 256, buf, None)
        pname = buf.value.decode("utf-8", errors="replace").strip()
        n_dev = ct.c_uint32(0)
        if lib.clGetDeviceIDs(plats[pi], CL_DEVICE_TYPE_GPU, 0, None, ct.byref(n_dev)) != 0 or n_dev.value == 0:
            continue
        devs = (ct.c_void_p * n_dev.value)()
        lib.clGetDeviceIDs(plats[pi], CL_DEVICE_TYPE_GPU, n_dev.value, devs, None)
        for di in range(n_dev.value):
            lib.clGetDeviceInfo(devs[di], CL_DEVICE_NAME, 256, buf, None)
            dname = buf.value.decode("utf-8", errors="replace").strip()
            cu = ct.c_uint32(0)
            lib.clGetDeviceInfo(devs[di], CL_DEVICE_MAX_COMPUTE_UNITS, 4, ct.byref(cu), None)
            out.append({
                "index": len(out),
                "platform": pname,
                "name": dname,
                "cu": cu.value,
                "device_id": devs[di],
            })
    return out


class OpenClRdContext:
    """Reusable OpenCL GPU context & compiled kernel (reused across all tracks in batch mode)."""

    def __init__(self, device_index: int = 0):
        lib = _load_opencl()
        if lib is None:
            raise RuntimeError("OpenCL runtime library not found")
        devs = list_opencl_devices()
        if not devs:
            raise RuntimeError("No OpenCL GPU devices found")
        # Sort discrete GPUs (NVIDIA/AMD) ahead of Intel iGPU by default when device_index == 0
        def _rank(d):
            tag = (d["name"] + " " + d["platform"]).lower()
            is_discrete = any(k in tag for k in ("nvidia", "cuda", "amd", "radeon", "geforce", "quadro", "rtx", "gtx"))
            return (0 if is_discrete else 1, -d["cu"])
        devs_sorted = sorted(devs, key=_rank)
        if not (0 <= device_index < len(devs_sorted)):
            raise ValueError(f"OpenCL device index {device_index} out of range (found {len(devs_sorted)})")
        chosen = devs_sorted[device_index]
        self.lib = lib
        self.device_name = chosen["name"]
        self.platform_name = chosen["platform"]
        self.dev = ct.c_void_p(chosen["device_id"])

        err = ct.c_int32(0)
        dev_arr = (ct.c_void_p * 1)(self.dev)
        self.ctx = lib.clCreateContext(None, 1, dev_arr, None, None, ct.byref(err))
        if err.value != 0 or not self.ctx:
            raise RuntimeError(f"clCreateContext failed: {err.value}")
        self.queue = lib.clCreateCommandQueue(self.ctx, self.dev, 0, ct.byref(err))
        if err.value != 0 or not self.queue:
            raise RuntimeError(f"clCreateCommandQueue failed: {err.value}")

        cl_src_path = Path(__file__).resolve().parent / "kernels" / "flatflac_rd.cl"
        src_bytes = cl_src_path.read_bytes()
        src_ptr = ct.c_char_p(src_bytes)
        src_len = ct.c_size_t(len(src_bytes))
        self.prog = lib.clCreateProgramWithSource(self.ctx, 1, ct.byref(src_ptr), ct.byref(src_len), ct.byref(err))
        if err.value != 0:
            raise RuntimeError(f"clCreateProgramWithSource failed: {err.value}")
        b_err = lib.clBuildProgram(self.prog, 1, dev_arr, b"-cl-fast-relaxed-math", None, None)
        if b_err != 0:
            log_sz = ct.c_size_t(0)
            lib.clGetProgramBuildInfo(self.prog, self.dev, CL_PROGRAM_BUILD_LOG, 0, None, ct.byref(log_sz))
            log_buf = ct.create_string_buffer(max(log_sz.value, 1))
            lib.clGetProgramBuildInfo(self.prog, self.dev, CL_PROGRAM_BUILD_LOG, log_sz.value, log_buf, None)
            raise RuntimeError(f"OpenCL build failed ({b_err}):\n{log_buf.value.decode('utf-8', errors='replace')}")
        self.kernel = lib.clCreateKernel(self.prog, b"estimate_rd_table", ct.byref(err))
        if err.value != 0 or not self.kernel:
            raise RuntimeError(f"clCreateKernel failed: {err.value}")
        self._lock = threading.Lock()

    def estimate_rd_matrix(
        self,
        a: np.ndarray,
        cap: np.ndarray,
        opts: np.ndarray,
        bits: int,
        is_mono: bool = False,
    ) -> tuple[np.ndarray, np.ndarray]:
        """Compute full (M, N) estimated FLAC frame bytes and exact (M, N, 4) normalized MSE on GPU."""
        lib = self.lib
        a = np.ascontiguousarray(a, dtype=np.int32)
        cap = np.ascontiguousarray(cap, dtype=np.int32)
        opts = np.ascontiguousarray(opts, dtype=np.int32)
        M, N = opts.shape
        out_bytes = np.empty((M, N), dtype=np.int64)
        out_mse_u64 = np.empty((M, N, 4), dtype=np.uint64)

        err = ct.c_int32(0)
        b_pcm = lib.clCreateBuffer(self.ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, a.nbytes, a.ctypes.data, ct.byref(err))
        assert err.value == 0, f"pcm buf {err.value}"
        b_cap = lib.clCreateBuffer(self.ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, cap.nbytes, cap.ctypes.data, ct.byref(err))
        assert err.value == 0, f"cap buf {err.value}"
        b_opt = lib.clCreateBuffer(self.ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, opts.nbytes, opts.ctypes.data, ct.byref(err))
        assert err.value == 0, f"opt buf {err.value}"
        b_out_r = lib.clCreateBuffer(self.ctx, CL_MEM_WRITE_ONLY, out_bytes.nbytes, None, ct.byref(err))
        assert err.value == 0, f"out_r buf {err.value}"
        b_out_m = lib.clCreateBuffer(self.ctx, CL_MEM_WRITE_ONLY, out_mse_u64.nbytes, None, ct.byref(err))
        assert err.value == 0, f"out_m buf {err.value}"

        with self._lock:
            try:
                args = [
                    (ct.c_void_p(b_pcm), ct.sizeof(ct.c_void_p)),
                    (ct.c_void_p(b_cap), ct.sizeof(ct.c_void_p)),
                    (ct.c_void_p(b_opt), ct.sizeof(ct.c_void_p)),
                    (ct.c_int32(N), 4),
                    (ct.c_int32(M), 4),
                    (ct.c_int32(bits), 4),
                    (ct.c_int32(1 if is_mono else 0), 4),
                    (ct.c_void_p(b_out_r), ct.sizeof(ct.c_void_p)),
                    (ct.c_void_p(b_out_m), ct.sizeof(ct.c_void_p)),
                ]
                for idx, (val, sz) in enumerate(args):
                    e = lib.clSetKernelArg(self.kernel, idx, sz, ct.byref(val))
                    if e != 0:
                        raise RuntimeError(f"clSetKernelArg({idx}) failed: {e}")

                wg = 128
                gsize = ct.c_size_t(M * N * wg)
                lsize = ct.c_size_t(wg)
                e = lib.clEnqueueNDRangeKernel(self.queue, self.kernel, 1, None, ct.byref(gsize), ct.byref(lsize), 0, None, None)
                if e != 0:
                    raise RuntimeError(f"clEnqueueNDRangeKernel failed: {e}")
                lib.clFinish(self.queue)

                e1 = lib.clEnqueueReadBuffer(self.queue, b_out_r, 1, 0, out_bytes.nbytes, out_bytes.ctypes.data, 0, None, None)
                e2 = lib.clEnqueueReadBuffer(self.queue, b_out_m, 1, 0, out_mse_u64.nbytes, out_mse_u64.ctypes.data, 0, None, None)
                if e1 != 0 or e2 != 0:
                    raise RuntimeError(f"clEnqueueReadBuffer failed: {e1}, {e2}")
            finally:
                for buf in (b_pcm, b_cap, b_opt, b_out_r, b_out_m):
                    if buf:
                        lib.clReleaseMemObject(buf)
        scale = float(1 << (bits - 1))
        out_mse = out_mse_u64.astype(np.float64) / (1024.0 * scale * scale)
        return out_bytes, out_mse


_OPENCL_CACHE: dict[int, OpenClRdContext] = {}


def get_opencl_context(device_index: int = 0) -> OpenClRdContext:
    if device_index not in _OPENCL_CACHE:
        _OPENCL_CACHE[device_index] = OpenClRdContext(device_index)
    return _OPENCL_CACHE[device_index]
