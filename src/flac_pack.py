"""Native FLAC prediction search. No waveform changes. Fixed 2048-sample blocks."""
from pathlib import Path
import ctypes as ct
from functools import lru_cache
import numpy as np
from src.flac_meter import library,WRITE
ROOT=Path(__file__).resolve().parents[1]
SUPPORTED_RATES = (44100, 48000, 96000)
# level, max LPC order, exhaustive search, apodization
PROFILES=[(5,8,0,None),(8,12,0,None),(8,12,1,None),
          (8,12,1,b'hann'),(8,12,1,b'tukey(0.05)'),(8,12,1,b'partial_tukey(2)')]

@lru_cache(None)
def setup():
    lib=library()
    for key,t in [('max_lpc_order',ct.c_uint),('do_exhaustive_model_search',ct.c_int),('apodization',ct.c_char_p)]:
        f=getattr(lib,'FLAC__stream_encoder_set_'+key)
        f.argtypes=[ct.c_void_p,t]
        f.restype=ct.c_int
        setattr(lib,'set_'+key,f)
    return lib

def packets(pcm,fs,b,profile,block=2048):
    if block not in (512,1024,2048,4096,4608):
        raise ValueError('Invalid block size')
    if not (pcm.dtype==np.int32 and pcm.flags.c_contiguous and pcm.ndim==2 and pcm.shape[1] in (1,2) and 0<len(pcm)<2**30 and fs in SUPPORTED_RATES and b in (16,24)):
        raise ValueError('Expected interleaved mono or stereo PCM')
    ch=pcm.shape[1]
    lib=setup()
    chunks=[]
    header=[]
    @WRITE
    def write(_,buf,size,n,index,client):
        (chunks if n else header).append(ct.string_at(buf,size))
        return 0
    level,order,exhaust,window=PROFILES[profile]
    enc=lib.new()
    if not enc: raise MemoryError
    try:
        for k,v in [('compression_level',level),('channels',ch),('bits_per_sample',b),('sample_rate',fs),('blocksize',block),('max_lpc_order',order),('do_exhaustive_model_search',exhaust),('apodization',window)]:
            if v is not None and not getattr(lib,'set_'+k)(enc,v):
                raise ValueError(k)
        if lib.init_stream(enc,write,None,None,None,None)!=0:raise RuntimeError('init failed')
        if not lib.process_interleaved(enc,pcm.ctypes.data,len(pcm)) or not lib.finish(enc):
            raise RuntimeError('libFLAC failure')
    finally:
        lib.delete(enc)
    if len(chunks)!=(len(pcm)+block-1)//block:raise ValueError('frame count')
    return b''.join(header),chunks

@lru_cache(None)
def native():
    fn=ct.CDLL(str(ROOT/'bin/flatflac_features.dll')).frame_features
    fn.argtypes=[ct.c_void_p,ct.c_int,ct.c_int,ct.c_void_p]
    fn.restype=None
    return fn

def features(pcm,b):
    if not (pcm.ndim==2 and pcm.shape[1]==2 and pcm.dtype==np.int32 and pcm.flags.c_contiguous and 0<len(pcm)<2**30 and b in (16,24)):
        raise ValueError('PCM layout')
    x=np.empty(((len(pcm)+2047)//2048,24),np.float32)
    native()(pcm.ctypes.data,len(pcm),b,x.ctypes.data)
    return x

def integer(x,b):
    return np.ascontiguousarray(np.rint(x.T*(1<<(b-1))),dtype=np.int32)

def top(s):
    return np.argsort(-s,kind='stable')[:len(s)//4]

def predict(x,m):
    z=np.clip((x-m['mu'])/m['sd'],-5,5)
    return (np.maximum(z@m['w']+m['b'],0)@m['v']+m['c']).ravel()

def stream(pcm,fs,b,mode,model=None,block=2048):
    """One coherent fixed-block stream. Preserve original frame numbers even on sparse passes."""
    import hashlib
    if pcm.min()<-(1<<(b-1)) or pcm.max()>=(1<<(b-1)):
        raise ValueError('Out of range')
    primary={'L5':0,'L8':1,'exhaustive':2,'neural':0,'even':0,'oracle6':2}[mode]
    if mode in ('neural','even') and block!=2048:
        raise ValueError('Selector trained for 2048 only')
    h,a=packets(pcm,fs,b,primary,block)
    if mode in ('neural','even'):
        idx=top(predict(features(pcm,b),model)) if mode=='neural' else np.arange(0,len(a)//4*4,4)
        masked=np.zeros_like(pcm)
        for i in idx:
            sl=slice(i*2048,(i+1)*2048)
            masked[sl]=pcm[sl]
        _,alt=packets(masked,fs,b,2)
        for i in idx:
            if len(alt[i])<len(a[i]):a[i]=alt[i]
    elif mode=='oracle6':
        for k in range(len(PROFILES)):
            if k!=primary:
                _,alt=packets(pcm,fs,b,k,block)
                a=[min(pair,key=len) for pair in zip(a,alt)]
    return assemble(pcm,b,h,a)

def assemble(pcm,b,h,a):
    """Join measured packets with their original numbering and update STREAMINFO."""
    import hashlib
    if h[:8]!=b'fLaC\x00\x00\x00\x22':raise ValueError('Unexpected metadata')
    header=bytearray(h)
    lengths=list(map(len,a))
    header[12:15]=min(lengths).to_bytes(3,'big')
    header[15:18]=max(lengths).to_bytes(3,'big')
    header[18:26]=((int.from_bytes(h[18:26],'big') & ~((1<<36)-1))|len(pcm)).to_bytes(8,'big')
    # STREAMINFO checksum over interleaved signed little-endian samples.
    md=hashlib.md5()
    for j in range(0,len(pcm),262144):
        z=pcm[j:j+262144].astype('<i4',copy=False).view('u1').reshape(-1,4)
        md.update(z[:,:b//8].tobytes())
    header[26:42]=md.digest()
    return bytes(header)+b''.join(a)

