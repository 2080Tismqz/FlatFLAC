"""FlatFLAC. Lossy PCM preprocessing, standard FLAC playback. Tags are omitted."""
import argparse,io,json,math,os,sys,subprocess,tempfile,time
from pathlib import Path
import numpy as np
import soundfile as sf
from scripts.encode_track import rescue
from scripts.encode_core import encode_pcm
from src.flat_lattice import read_pcm
from src.flac_pack import stream

VERSION='1.0.0'
PRESETS={'compact':45,'balanced':55,'quality':65}

class BudgetError(Exception):pass

def score(x,buf,fs,b):
    power=error=0.
    blocks=[]
    with sf.SoundFile(io.BytesIO(buf)) as f:
        if (f.samplerate,f.channels,f.frames,f.subtype)!=(fs,2,len(x),'PCM_'+str(b)):
            raise RuntimeError('Stream geometry changed')
        for pos in range(0,len(x),262144):
            a=x[pos:pos+262144].astype('d')
            y=f.read(len(a),dtype='int32',always_2d=True)
            if y.shape!=a.shape:raise RuntimeError('Truncated decode')
            d=a-(y>>(32-b))
            p=(a*a).sum(axis=1)
            e=(d*d).sum(axis=1)
            power+=float(p.sum());error+=float(e.sum())
            n=len(a)//512*512
            if n:
                pb=p[:n].reshape(-1,512).sum(1)
                eb=e[:n].reshape(-1,512).sum(1)
                scale=2.**(2*b-2)
                active=pb>1024e-6*scale
                blocks.append(10*np.log10((pb[active]+1e-18*scale)/(eb[active]+1e-18*scale)))
    if not power and error:raise RuntimeError('Silence was altered')
    values=np.concatenate(blocks) if blocks else []
    tail=[None,None]
    if error and len(values):
        tail=[float(np.percentile(values,1)),float(np.percentile(np.clip(values,-20,140),10))]
    return dict(exact=not error,snr_db=10*math.log10(power/error) if error else None,p01_db=tail[0],p10_db=tail[1])

def select(x,fs,b,rate,goal,workers,trace):
    factor=fs/125/len(x)
    raw=stream(x,fs,b,'L8',block=4096)
    budget=round(rate*125*len(x)/fs) if rate is not None else None
    def candidate(size,memo):
        t=size*factor
        if size>=len(raw):
            alt=stream(x,fs,b,'L8',block=2048)
            return min(raw,alt,key=len),'lossless_in_budget'
        buf,info=encode_pcm(x,fs,b,t,workers=workers,post=rescue,reuse=True,memo=memo)
        if len(buf)>=len(raw):return raw,'smaller_lossless'
        return buf,('lossless' if info['fallback'] else 'rescued' if info.get('accepted') else 'flatflac')
    if rate is not None:
        if not budget:raise BudgetError('Budget rounds to zero bytes')
        buf,why=candidate(budget,None)
        trace.append(dict(budget=budget,bytes=len(buf)))
        if len(buf)>budget:
            raise BudgetError(f'Budget {budget} bytes infeasible in this search. Smallest tried {len(buf)} bytes ({len(buf)*factor:.5f} kbps)')
        return buf,why
    # Estimate the crossover from the source RMS, then refine with actual decodes.
    if not np.any(x):return candidate(len(raw),None)
    best,reason=candidate(len(raw),None)
    ceiling=len(best)
    cache={};seen={}
    def probe(size):
        nonlocal best,reason
        size=min(ceiling,max(1,int(size)))
        if size==ceiling:return True
        if size in seen:return seen[size]
        buf,why=candidate(size,cache)
        met=score(x,buf,fs,b)
        ok=met['exact'] or met['snr_db']>=goal
        trace.append(dict(budget=size,bytes=len(buf),snr_db=met['snr_db'],pass_snr=ok))
        if ok and len(buf)<len(best):best,reason=buf,why
        seen[size]=ok
        return ok
    lo,hi=0,ceiling
    for frac in (.25,.50,.75):
        size=int(frac*ceiling)
        if probe(size):hi=size;break
        lo=size
    for _ in range(8):
        if hi-lo<=1:break
        mid=(hi+lo)//2
        if probe(mid):hi=mid
        else:lo=mid
    step=max(1,hi-lo)
    for size in (lo-step,hi+step,(hi+lo)//2):probe(size)
    return best,reason

def run(a):
    start=time.perf_counter()
    p,out=a.source,a.output
    if out.suffix.lower()!='.flac' or os.path.lexists(out) or p.resolve()==out.resolve():
        raise ValueError('Choose a new .flac path')
    if not out.parent.is_dir():raise ValueError('Output folder does not exist')
    goal=PRESETS.get(a.auto,a.snr)
    target=a.bitrate if goal is None else goal
    if not math.isfinite(target) or target<=0 or target>1e9:raise ValueError('Invalid target')
    f=sf.info(str(p))
    if (f.format not in ('WAV','WAVEX','FLAC') or f.subtype not in ('PCM_16','PCM_24')
        or f.channels!=2 or f.samplerate not in (44100,48000) or not 0<f.frames<2**30):
        raise ValueError('Expected nonempty stereo PCM16/24 WAV or FLAC at 44100/48000 Hz')
    x,fs,b=read_pcm(p)
    if len(x)!=f.frames:raise RuntimeError('Truncated input')
    trace=[]
    buf,why=select(x,fs,b,a.bitrate,goal,a.workers,trace)
    stats=score(x,buf,fs,b)
    if goal is not None and not stats['exact'] and stats['snr_db']<goal:raise RuntimeError('SNR verification failed')
    verifier=Path(__file__).resolve().parent/'bin/flac.exe' if os.name=='nt' else '/usr/bin/flac'
    if os.name!='nt' and not Path(verifier).exists():verifier='flac'
    with tempfile.TemporaryDirectory(dir=out.parent,prefix='.flatflac-') as td:
        tmp=Path(td)/'stream.flac'
        tmp.write_bytes(buf)
        subprocess.run([str(verifier),'-s','-t',str(tmp)],check=True)
        if os.name=='nt':os.rename(tmp,out)
        else:os.link(tmp,out)
    dt=time.perf_counter()-start
    return dict(version=VERSION,mode='auto' if a.auto else 'snr' if goal else 'bitrate',
        preset=a.auto,target_snr_db=goal,target_kbps=a.bitrate,bytes=len(buf),kbps=len(buf)*fs/125/len(x),
        bits=b,sample_rate=fs,frames=len(x),reason=why,workers=a.workers,probes=len(trace),
        seconds=dt,rt=len(x)/fs/dt,**stats,**({'trace':trace} if a.trace else {}))

def main():
    parser=argparse.ArgumentParser(prog='flatflac',description=__doc__)
    parser.add_argument('--version',action='version',version='FlatFLAC '+VERSION)
    parser.add_argument('source',type=Path);parser.add_argument('output',type=Path)
    g=parser.add_mutually_exclusive_group(required=True)
    g.add_argument('--bitrate',type=float,help='whole-file average ceiling in decimal kbps')
    g.add_argument('--snr',type=float,help='minimum full-band SNR in dB')
    g.add_argument('--auto',choices=PRESETS,help='compact 45 / balanced 55 / quality 65 dB')
    parser.add_argument('--workers',type=int,choices=range(1,5),default=3)
    parser.add_argument('--json',action='store_true')
    parser.add_argument('--trace',action='store_true',help='include trial budgets in JSON')
    a=parser.parse_args()
    try:
        r=run(a)
    except Exception as e:
        code=3 if isinstance(e,BudgetError) else 2 if isinstance(e,ValueError) else 4
        if a.json:print(json.dumps(dict(error=str(e),exit_code=code)))
        print('flatflac:',e,file=sys.stderr)
        return code
    if a.json:print(json.dumps(r,allow_nan=False))
    else:
        q='lossless (exact)' if r['exact'] else f"SNR {r['snr_db']:.3f} dB (P10 {r['p10_db']:.2f}, P01 {r['p01_db']:.2f})"
        tgt=f"{r['target_kbps']:g} kbps" if r['mode']=='bitrate' else f"{r['target_snr_db']:g} dB" + (f" ({r['preset']})" if r['preset'] else '')
        print(f"flatflac {VERSION}: {r['kbps']:.3f} kbps (target {tgt}) | {q} | {r['reason']} | probes={r['probes']} | {r['seconds']:.2f}s ({r['rt']:.2f}x)",file=sys.stderr)
    return 0
if __name__=='__main__':sys.exit(main())
