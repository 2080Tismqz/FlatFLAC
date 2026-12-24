"""FlatFLAC track encoder with near-lossless candidate rescue. Stereo PCM only, metadata omitted."""
from pathlib import Path
import argparse,io,json,subprocess,tempfile,time
import numpy as np
import soundfile as sf
from scripts.encode_core import encode_pcm
from src.flat_lattice import ROOT,read_pcm
from src.flac_pack import stream
from src.rate_search import trial,solve

def rescue(a,cap,sig,y,selected,choice,k,mask,rates,mse,res,n,fs,b,h,engine):
    # Sorted k has an explicit max in its final row. Detect collapse at the zero end only.
    holes=(k[-2]==0)&(cap>1)
    hit=holes&(selected>2)
    if not hit.any() or res['infeasible']:return y,res,{}
    budget=res['total_bytes']
    extra=trial(a,cap,2,n,fs,b,h,engine)
    keys,new,err=solve(k,mask,rates,mse,sig,n,fs,h,budget,[extra])
    old=mse[choice,np.arange(len(a))]
    active=sig.ravel()>1e-6
    active[n//512:]=False
    def tail(e):
        if not active.any():return 0.
        return float(np.percentile(10*np.log10((sig.ravel()[active]+1e-18)/(e.ravel()[active]+1e-18)),1))
    if (new['total_bytes']>budget or new['cost']>=res['cost'] or err.sum()>old.sum()
        or tail(err)<tail(old)):return y,res,dict(extra_passes=1,accepted=False)
    z,_,ov=engine(a,cap,keys,b)
    return z,new,dict(extra_passes=1,accepted=True,base_bytes=budget,collapsed=int(holes.sum()),
        selected_cap=int(hit.sum()),changed_frames=int(np.sum(keys!=selected)),final_overflow=ov,
        cost_ratio=float(new['cost']/res['cost']))

def encode_track(source,out,target=440,prefer_lossless=False,workers=8):
    if out.exists() or out.suffix.lower()!='.flac':raise ValueError('Choose a new .flac path')
    if not np.isfinite(target) or target<=0 or workers not in range(1,17):raise ValueError('Invalid target or worker count')
    start=time.perf_counter()
    x,fs,b=read_pcm(source)
    if fs not in (44100,48000):raise ValueError('Expected 44.1 or 48 kHz')
    size=round(target*125*len(x)/fs)
    # The optional policy is defined against a real -8, block 4096 reference, not tagged input size.
    raw4096=stream(x,fs,b,'L8',block=4096)
    rawsize=len(raw4096)
    prefer=prefer_lossless and 10*size>=9*rawsize
    if size>=rawsize or prefer:
        raw2048=stream(x,fs,b,'L8',block=2048)
        buf=min(raw4096,raw2048,key=len)
        meta=dict(reason='lossless_in_budget' if len(buf)<=size else 'explicit_lossless_preference',
                  lossless=True,block=4096 if buf is raw4096 else 2048)
    else:
        buf,stats=encode_pcm(x,fs,b,target,workers=workers,post=rescue,reuse=True)
        if len(buf)>=rawsize:
            buf=raw4096
            meta=dict(reason='smaller_lossless',lossless=True,block=4096)
        else:
            meta=dict(reason='lossless' if stats['fallback'] else 'rescued' if stats.get('accepted') else 'flatflac',
                      block=2048,lossless=stats['fallback'],search=stats)
    y,sr=sf.read(io.BytesIO(buf),dtype='int32',always_2d=True)
    if sr!=fs or y.shape!=x.shape:raise ValueError('Audio geometry changed')
    exact=np.array_equal(x,y>>(32-b))
    if meta['lossless'] and not exact:raise ValueError('Lossless check failed')
    with tempfile.TemporaryDirectory() as td:
        test=Path(td)/'stream.flac';test.write_bytes(buf)
        subprocess.run([str(ROOT/'bin/flac.exe'),'-s','-t',test],check=True)
    with out.open('xb') as f:f.write(buf)
    elapsed=time.perf_counter()-start
    meta.update(bytes=len(buf),kbps=len(buf)*fs/125/len(x),exact=exact,target=target,
                over_budget=len(buf)>size,lossless4096_bytes=rawsize,seconds=elapsed,rt=len(x)/fs/elapsed)
    return meta

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path);p.add_argument('out',type=Path)
    p.add_argument('--target',type=float,default=440)
    p.add_argument('--prefer-lossless',action='store_true',help='Permit exceeding target at >=90 percent of lossless -8/4096 rate')
    p.add_argument('--workers',type=int,choices=range(1,17),default=8)
    print(json.dumps(encode_track(**vars(p.parse_args()))))
