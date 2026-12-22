"""Stage portable copies of the frozen modules without changing research hashes."""
import sys,shutil
from pathlib import Path
files=['src/'+x for x in 'flac_pack flat_lattice native_bridge lattice_policy packet_cache rate_search flac_meter'.split()]+['scripts/encode_core','scripts/encode_track']
def stage(dest,linux):
    for name in files:
        path=Path(name+'.py')
        out=dest/path
        out.parent.mkdir(exist_ok=True,parents=True)
        (out.parent/'__init__.py').touch()
        s=path.read_text(encoding='utf-8-sig')
        if name=='src/flat_lattice':
            s=s.split('def compute_metrics')[0].replace('from scipy.fft import rfft','')
        if name=='scripts/encode_track':s=s.split('def encode_track(')[0]
        if name=='scripts/encode_core':
            s=s.split('def encode(source')[0].replace('post=None,reuse=False','post=None,reuse=False,memo=None')
            old='        h,frames=packets(y.reshape(-1,2)[:n],fs,b,1)'
            assert old in s
            s=s.replace(old,"""        # Per-input cache. Reuse only identical candidates at identical frame positions.
        if memo is not None:
            keys=[(j,int(v)) for j,v in enumerate(k)]
            cached=[memo.get(key) for key in keys]
            y[np.fromiter((v is not None for v in cached),bool,count=N)]=0
        h,frames=packets(y.reshape(-1,2)[:n],fs,b,1)
        if memo is not None:
            for j,key in enumerate(keys):
                if active is not None and not active[j]:continue
                if cached[j] is not None:frames[j]=cached[j]
                else:memo[key]=frames[j]""")
        if linux:
            s=s.replace("Path(__file__).resolve().parents[1] / \"bin/libFLAC.dll\"","'libFLAC.so.12'")
            s=s.replace('flatflac_kernel.dll','flatflac_kernel.so').replace('flatflac_rust.dll','flatflac_rust.so').replace('fn=lib.flatflac_rust','fn=lib.render_rust')
        out.write_text(s,encoding='utf8')
    for name in ['flatflac.py','README.md','CHANGELOG.md','LICENSE']:
        shutil.copyfile('cli/'+name,dest/name)
if __name__=='__main__':stage(Path(sys.argv[1]),'--linux' in sys.argv)
