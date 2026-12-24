"""Flat encoder. Standard FLAC with lossy PCM quantization. Metadata not copied."""
from concurrent.futures import ThreadPoolExecutor
import argparse, json, subprocess, tempfile, time
from pathlib import Path
import numpy as np
from src.flat_lattice import read_pcm,choose_lagrangian,encode_with_fallback,ROOT
from src.flac_pack import packets,setup as init_flac
from src.lattice_policy import propose
from src.native_bridge import setup,render,rust_render
def encode_pcm(x,fs,b,target,backend='rust',workers=8,post=None,reuse=False):
    if fs not in (44100,48000) or not 1<=workers<=16:raise ValueError('Use 44.1/48 kHz and 1 to 16 workers')
    init_flac()
    engine={'rust':rust_render,'c':render}[backend]
    a,cap,sig=setup(x,b)
    n=len(x);N=len(a)
    cache={} if reuse else None
    def measure(k,active=None):
        y,m,ov=engine(a,cap,k,b)
        if reuse and active is not None:
            y[~active]=0
        h,frames=packets(y.reshape(-1,2)[:n],fs,b,1)
        return np.fromiter(map(len,frames),dtype='int64',count=N),m,h,frames if reuse else None
    probes=[]
    header=None
    h=None
    def pilot(k):
        nonlocal header,h
        r,e,h,frames=measure(k)
        header=len(h)
        if reuse:
            cache.update(((j,int(key)),frames[j]) for j,key in enumerate(k))
        probes.append((k,r,e))
        return (r.sum()+header)*fs/125/n
    opts,calls,bias=propose(sig,cap,b,fs,target,pilot)
    opts.sort(axis=0)
    # Only meter new (frame, k) pairs. Silent placeholders preserve FLAC frame numbering.
    known=np.zeros_like(opts,dtype=bool)
    rates=np.zeros_like(opts,dtype='int64')
    errors=np.zeros((*opts.shape,4),'d')
    for k,r,e in probes:
        match=opts==k
        i,j=np.nonzero(match)
        rates[i,j]=r[j];errors[i,j]=e[j]
        known|=match
    unique=np.vstack([np.ones(N,bool),np.diff(opts,axis=0)!=0])
    i,j=np.nonzero(unique&~known)
    rank=np.cumsum(unique&~known,axis=0)[i,j]-1
    pending=np.zeros((int(rank.max())+1 if len(rank) else 0,N),'i')
    pending[rank,j]=opts[i,j]
    active=np.zeros_like(pending,dtype=bool)
    active[rank,j]=True
    with ThreadPoolExecutor(workers) as pool:
        for pos,(r,e,h,frames) in enumerate(pool.map(measure,pending,active)):
            header=len(h)
            mask=rank==pos
            u,v=i[mask],j[mask]
            rates[u,v]=r[v];errors[u,v]=e[v]
            if reuse:
                cache.update(((int(f),int(pending[pos,f])),frames[f]) for f in v)
    # Duplicate slots excluded, so their placeholders cannot be selected.
    choice,res=choose_lagrangian(rates,errors,sig.astype('f').astype('d'),n,fs,header,target,mask=unique)
    selected=opts[choice,np.arange(N)]
    y,_,ov=engine(a,cap,selected,b)
    extra={}
    if post is not None:
        y,res,extra=post(a,cap,sig,y,selected,choice,opts,unique,rates,errors,res,n,fs,b,header,engine)
    y=y.reshape(-1,2)[:n]
    if reuse:
        from src.packet_cache import finish
        # There may be no pending passes when all frames are silent.
        buf,fb,original=finish(x,y,fs,b,h,cache,selected,res,extra)
    else:
        buf,z,fb,original=encode_with_fallback(x,y,fs,b)
    if not reuse and not fb and extra.get('base_bytes',0)>=original:
        # A post-pass must never replace the baseline's lossless fallback with a lossy file.
        buf,z,fb,original=encode_with_fallback(x,x,fs,b)
    if len(buf)!=(original if fb else res['total_bytes']):raise RuntimeError('Byte estimate mismatch')
    if fb and extra.get('base_bytes',res['total_bytes'])<original:raise RuntimeError('Unexpected fallback')
    return buf,dict(kbps=len(buf)*fs/125/n,bytes=len(buf),fallback=fb,
        infeasible=len(buf)>round(target*125*n/fs),minimum_tried_kbps=min(original,res['min_achievable_bytes'])*fs/125/n,
        ms_overflow=ov,bias=bias,pilots=len(calls),meter_passes=len(calls)+len(pending)+extra.get('extra_passes',0),backend=backend,**extra)
def encode(source,out,target=440,backend='rust',workers=8,post=None,reuse=False):
    if out.exists() or out.suffix.lower()!='.flac':raise ValueError('Choose a new .flac file')
    start=time.perf_counter()
    x,fs,b=read_pcm(source)
    buf,r=encode_pcm(x,fs,b,target,backend,workers,post,reuse)
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)/'test.flac';p.write_bytes(buf)
        subprocess.run([str(ROOT/'bin/flac.exe'),'-s','-t',str(p)],check=True)
    with out.open('xb') as f:f.write(buf)
    dt=time.perf_counter()-start
    r.update(seconds=dt,rt=len(x)/fs/dt)
    return r
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path);parser.add_argument('out',type=Path)
    parser.add_argument('--target',type=float,default=440)
    parser.add_argument('--backend',choices=['rust','c'],default='rust')
    parser.add_argument('--workers',type=int,choices=range(1,17),default=8)
    args=parser.parse_args()
    print(json.dumps(encode(**vars(args))))
