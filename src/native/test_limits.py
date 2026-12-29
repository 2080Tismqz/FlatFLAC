"""Native release regressions. Run with python test_limits.py EXE [cpu vulkan opencl]."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf

def run(exe, backends):
    flac = os.getenv("FLAC_TEST_BIN") or shutil.which("flac")
    ffmpeg = os.getenv("FFMPEG_TEST_BIN") or shutil.which("ffmpeg")
    assert flac, "FLAC_TEST_BIN must point to the official FLAC utility"
    rng = np.random.default_rng(140)
    with tempfile.TemporaryDirectory() as td:
        w = Path(td) / "input.wav"
        f = w.with_suffix(".flac")
        for bits, fs in ((16, 44100), (24, 48000), (24, 96000)):
            n = fs * 2 + 233
            x = rng.integers(-10000, 10000, (n, 2), dtype=np.int32) if bits == 16 else rng.integers(-2700000,2700000,(n,2),dtype=np.int32)
            # A correlated signal with changing block energy and both odd/even sums.
            x[:,1] = x[:,0] + (x[:,1] >> 4)
            x[::3] >>= 3
            x[:n//4] >>= 4
            x[:512] = 41
            x[512:1024] = [42,41]
            x[1024:1536] = 0
            x[1536:1539] = [[-(1 << (bits-1)),(1 << (bits-1))-1],[11,-11],[13,-13]]
            sf.write(w,x << (32-bits),fs,subtype=f'PCM_{bits}')
            rates = [round(fs * scale / 48000,4) for scale in (558.11,634.29,715.43,808.77)]
            cases = [['--bitrate', str(r)] for r in rates] + [
                ['--bitrate',str(rates[2]),'--compat'], ['--snr','55'],
                ['--auto','balanced'], ['--auto','balanced','--max-bitrate',str(rates[1])]]
            for backend in backends:
                for j,args in enumerate(cases):
                    cmd = [str(exe),str(w),'-o',str(f),'--force','--backend',backend,*args,'--verify','--json']
                    p = subprocess.run(cmd,capture_output=True,timeout=90)
                    assert p.returncode == 0, (cmd,p.stdout,p.stderr)
                    info = json.loads(p.stdout)
                    assert info['backend'].startswith(backend),info
                    assert info['repair_excess_bytes'] >= 0
                    if not info['budget_bytes'] or info.get('kept_original'):
                        assert info['repair_excess_bytes'] == 0
                    assert info['verified'] and not info['new_clips'] and not info['t_viol_samples']
                    raw=f.read_bytes()
                    assert raw[:4]==b'fLaC' and b'FlatFLAC 1.4.1' in raw
                    off=4
                    while True:
                        last=raw[off]&128
                        off+=4+int.from_bytes(raw[off+1:off+4],'big')
                        if last:break
                    compat='--compat' in args
                    assert raw[off:off+2]==(b'\xff\xf8' if compat else b'\xff\xf9')
                    assert (b'compat-2048' in raw[:off])==compat
                    assert len(raw)-off+42==info['core_bytes'] and len(raw)==info['out_bytes']
                    if '--bitrate' in args or '--max-bitrate' in args:
                        k=args.index('--bitrate') if '--bitrate' in args else args.index('--max-bitrate')
                        cap=int(float(args[k+1])*125*n/fs+.5)
                        assert cap==info['budget_bytes'] and info['core_bytes']<=cap
                    else:
                        assert info['budget_bytes']==0 and info['snr_db']>=55
                    subprocess.run([flac,'-s','-t',str(f)],check=True)
                    y,sr=sf.read(f,dtype='int32',always_2d=True)
                    assert sr==fs and x.shape==y.shape
                    if ffmpeg:
                        other=subprocess.check_output([ffmpeg,'-v','error','-c:a','flac','-i',str(f),'-f','s32le','-acodec','pcm_s32le','-'])
                        assert y.astype('<i4').tobytes()==other
                    def blocks(t):
                        return np.pad(t,((0,-n%512),(0,0))).reshape(-1,512,2)
                    tol=np.maximum(1 if bits==16 else 16, .05*np.sqrt((blocks(x.astype('d'))**2).mean(1)))
                    assert (np.abs(blocks(x-(y>>(32-bits)))).max(1)<=tol+1e-9).all()
                    print(bits,fs,backend,j,info['core_bytes'],info['budget_bytes'],info['snr_db'],flush=True)
        # Infeasible requests must not replace an existing file, even under --force.
        f.write_bytes(b'keep')
        p=subprocess.run([str(exe),str(w),'-o',str(f),'--force','--bitrate','33','--json'],capture_output=True,timeout=20)
        assert p.returncode!=0 and json.loads(p.stdout)['status']=='error' and f.read_bytes()==b'keep',p
        sf.write(w,np.full((4096,2),41,dtype=np.int16),44100,subtype='PCM_16')
        subprocess.run([str(exe),str(w),'-o',str(f),'--force','--snr','55','--verify','--quiet'],check=True)
        subprocess.run([flac,'-s','-t',str(f)],check=True)
        assert np.max(abs(sf.read(f,dtype='int16')[0].astype('i4')-41))<=2
        print('PASS. FFmpeg comparison:',bool(ffmpeg))

if __name__=='__main__':
    run(Path(sys.argv[1]).resolve(),sys.argv[2:] or ['cpu'])

