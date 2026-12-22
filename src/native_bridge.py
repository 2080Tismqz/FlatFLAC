"""C/Python native bridge for FlatFLAC. No decoder extension."""
import ctypes as ct
from pathlib import Path
import numpy as np
from functools import lru_cache
@lru_cache(None)
def kernel():
    lib=ct.CDLL(str(Path(__file__).resolve().parents[1]/'bin/flatflac_kernel.dll'))
    p=ct.c_void_p;i=ct.c_int32
    for fn,signature in [(lib.flatflac_setup_stats,[p,i,i,p,p]),(lib.flatflac_cap,[p,i,i,p]),(lib.flatflac_render_and_mse,[p,p,p,i,i,p,p,p])]:
        fn.argtypes=signature;fn.restype=None
    return lib
def setup(x,b):
    if not (b in (16,24) and x.dtype==np.int32 and 0<len(x)<2**30 and x.shape==(len(x),2) and x.min()>=-(1<<(b-1)) and x.max()<(1<<(b-1))):raise ValueError('PCM range or shape')
    a=np.ascontiguousarray(np.pad(x,((0,(-len(x))%2048),(0,0)))).reshape(-1,2048,2)
    cap=np.empty(len(a),'i');sig=np.empty((len(a),4),'d')
    kernel().flatflac_setup_stats(a.ctypes.data,len(a),b,cap.ctypes.data,sig.ctypes.data)
    kernel().flatflac_cap(a.ctypes.data,len(a),b,cap.ctypes.data)
    return a,cap,sig
def render(a,cap,k,b):
    if not (a.dtype==cap.dtype==np.int32 and a.flags.c_contiguous and cap.flags.c_contiguous and a.shape==(len(cap),2048,2) and b in (16,24) and cap.max()<=b-6 and cap.min()>=0):raise ValueError('Invalid layout')
    k=np.ascontiguousarray(k,dtype='i')
    if k.shape!=cap.shape or np.any(k<0):raise ValueError('Invalid indices')
    y=np.empty_like(a);m=np.empty((len(a),4),'d');ov=ct.c_int32()
    kernel().flatflac_render_and_mse(a.ctypes.data,cap.ctypes.data,k.ctypes.data,len(a),b,y.ctypes.data,m.ctypes.data,ct.byref(ov))
    return y,m,ov.value

@lru_cache(None)
def rust():
    lib=ct.CDLL(str(Path(__file__).resolve().parents[1]/'bin/flatflac_rust.dll'))
    p=ct.c_void_p;i=ct.c_int32
    fn=lib.flatflac_rust
    fn.argtypes=[p,p,p,i,i,p,p,p]
    fn.restype=i
    return fn

def rust_render(a,cap,k,b):
    if not (a.dtype==cap.dtype==np.int32 and a.flags.c_contiguous and cap.flags.c_contiguous and a.shape==(len(cap),2048,2) and b in (16,24)):raise ValueError('Invalid layout')
    k=np.ascontiguousarray(k,dtype='i')
    if k.shape!=cap.shape:raise ValueError('Invalid indices')
    y=np.empty_like(a);m=np.empty((len(a),4),'d');ov=ct.c_int32()
    if rust()(a.ctypes.data,cap.ctypes.data,k.ctypes.data,len(a),b,y.ctypes.data,m.ctypes.data,ct.byref(ov)):
        raise ValueError('Rust renderer rejected arguments')
    return y,m,ov.value

