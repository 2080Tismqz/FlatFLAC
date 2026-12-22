import csv,json,tempfile,sys,hashlib,os
from pathlib import Path
import numpy as np,soundfile as sf
from types import SimpleNamespace
from flatflac import run,BudgetError
def check(src,t,mode,dest):
    a=SimpleNamespace(source=src,output=dest,workers=3,json=True,trace=False,**{m:t if mode==m else None for m in ('auto','bitrate','snr')})
    r=run(a)
    x,fs=sf.read(str(src));y,f=sf.read(str(dest))
    assert f==fs and x.shape==y.shape
    assert np.array_equal(x,y)==r['exact']
    if not r['exact']:
        db=10*np.log10(np.sum(x**2)/np.sum((x-y)**2))
        assert abs(db-r['snr_db'])<1e-7
        if mode!='bitrate':assert db>=r['target_snr_db']
    if mode=='bitrate':assert dest.stat().st_size<=round(t*125*len(x)/fs)
    r['sha256']=hashlib.sha256(dest.read_bytes()).hexdigest()
    dest.unlink()
    return r
def main():
    rows=[]
    with tempfile.TemporaryDirectory() as td:
        d=Path(td);out=d/'test 01.flac'
        for b,fs in [(16,44100),(24,48000)]:
            src=d/'source.wav'
            n=fs+113
            u=np.arange(n)/fs
            x=.65*np.sin(2*np.pi*440*u)+np.random.default_rng(b).normal(0,.03,n)
            x[:n//3]*=.001
            v=np.stack([x,-x],axis=1);v[-1]=[-1,1]
            sf.write(str(src),v,fs,subtype=f'PCM_{b}')
            for mode,t in [('bitrate',440),('snr',55),('auto','balanced'),('snr',180)]:
                r=check(src,t,mode,out);rows.append(r)
                if mode=='auto':assert rows[-2]['sha256']==r['sha256']
                if t==180:assert r['exact']
            try:check(src,1,'bitrate',out)
            except BudgetError:assert not out.exists()
            else:raise AssertionError('Infeasible budget accepted')
            for n in [1,2048,2049]:
                sf.write(str(src),np.zeros((n,2)),fs,subtype=f'PCM_{b}')
                assert check(src,55,'snr',out)['exact']
        if 'dev' in sys.argv:
            panel=json.loads(Path('benchmarks/local_panel.json').read_text(encoding='utf8'))
            for i in panel:
                if not i['track_id'].startswith('d'):continue
                p=i['path'];fs=i['sr'];n=fs*6
                x,s=sf.read(p,start=(i['frames']-n)//2,frames=n,dtype='int32')
                sf.write(str(src),x,s,subtype='PCM_'+str(i['bits']))
                for mode,targets in [('bitrate',[360,440,520,600]),('snr',range(40,81,5))]:
                    for t in targets:
                        r=check(src,t,mode,out);r['uid']=i['track_id'];rows.append(r)
                print(i['track_id'],flush=True)
        Path('qa17.json').write_text(json.dumps(rows,indent=2))
        print('PASS',len(rows))
if __name__=='__main__':main()
