"""In-memory libFLAC frame cost measurement; the final file still goes through flac."""
import ctypes as ct
from functools import lru_cache
from pathlib import Path

import numpy as np

P, U, I = ct.c_void_p, ct.c_uint32, ct.c_int
WRITE = ct.CFUNCTYPE(I, P, P, ct.c_size_t, U, U, P)


@lru_cache(maxsize=1)
def library():
    dll = Path(__file__).resolve().parents[1] / "bin/libFLAC.dll"
    if isinstance(dll, Path) and not dll.is_file():
        import ctypes.util
        import os
        dll = os.environ.get("FLATFLAC_LIBFLAC") or ct.util.find_library("FLAC") or ct.util.find_library("libFLAC")
        if not dll:
            raise OSError("Install libFLAC or set FLATFLAC_LIBFLAC to its absolute shared library path")
    lib = ct.CDLL(str(dll))
    def bind(name, result, *args):
        fn = getattr(lib, "FLAC__stream_encoder_"+name)
        fn.argtypes = args
        fn.restype = result
        setattr(lib, name, fn)
    bind("new", P)
    bind("delete", None, P)
    for name in ("compression_level","channels","bits_per_sample","sample_rate","blocksize"):
        bind("set_"+name,I,P,U)
    bind("init_stream", I, P, WRITE, P, P, P, P)
    bind("process_interleaved", I, P, P, U)
    bind("finish", I, P)
    return lib


def measure(y, fs, bits, block_size=512):
    """Return actual frame sizes and metadata length. Never retain encoded bytes."""
    if bits not in (16,24) or y.ndim!=2 or y.shape[0]!=2 or not 0<y.shape[1]<2**32:
        raise ValueError("Expected a non-empty stereo PCM chunk")
    if block_size not in (512,1024,2048,4096):
        raise ValueError("Unsupported frame size")
    lib = library()
    scale = 1 << (bits-1)
    pcm = np.ascontiguousarray(np.rint(y.T*scale).clip(-scale,scale-1), dtype=np.int32)
    packets = []
    header = 0

    @WRITE
    def write(_, buf, size, samples, frame, client):
        nonlocal header
        if samples:
            packets.append((samples,size))
        else:
            header += size
        return 0

    enc = lib.new()
    if not enc:
        raise MemoryError("FLAC encoder allocation failed")
    try:
        if not (lib.set_compression_level(enc,5) and lib.set_channels(enc,2)
                and lib.set_bits_per_sample(enc,bits) and lib.set_sample_rate(enc,fs)
                and lib.set_blocksize(enc,block_size)):
            raise RuntimeError("FLAC parameters rejected")
        if lib.init_stream(enc,write,None,None,None,None)!=0:
            raise RuntimeError("FLAC init failed")
        if not lib.process_interleaved(enc,pcm.ctypes.data,len(pcm)) or not lib.finish(enc):
            raise RuntimeError("FLAC measurement failed")
    finally:
        lib.delete(enc)
    if (sum(n for n,_ in packets)!=len(pcm) or any(n!=block_size for n,_ in packets[:-1])
            or len(packets)!=(len(pcm)+block_size-1)//block_size):
        raise RuntimeError("Unexpected FLAC frame boundaries")
    return np.asarray([size for _,size in packets]), header

