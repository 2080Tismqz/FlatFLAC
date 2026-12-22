import sys,shutil,subprocess
from pathlib import Path
root=Path('tmp/flatflac-win64')
dest=root/'bin'
dest.mkdir(exist_ok=True,parents=True)
cc=[sys.executable,'-m','ziglang','cc','-O3','-march=baseline','-ffp-contract=off','-s']
def call(*args):subprocess.run(args,check=True)
call('bin/rust-local/bin/rustc.exe','--edition=2021','--crate-type=staticlib','-C','panic=abort','-C','opt-level=3','-C','lto=fat','src/lattice_kernel.rs','-o','tmp/flatflac_rust.a')
call(*cc,'-shared','src/rust_export.c','tmp/flatflac_rust.a','-o',dest/'flatflac_rust.dll')
call(*cc,'-shared','src/stats_kernel.c','-o',dest/'flatflac_kernel.dll')
call(*cc,'-municode','cli/launcher.c','-o',root/'flatflac.exe')
for name in ('libFLAC.dll','flac.exe'):shutil.copy2(Path('bin')/name,dest)
for p in (root/'bin'/'flatflac_kernel.lib', root/'bin'/'rust_export.lib'):
    if p.exists(): p.unlink()
for p in Path('cli').glob('*'):
    if p.name in ('README.md','CHANGELOG.md','LICENSE'):
        shutil.copy2(p, root/p.name)
py=Path(sys.base_prefix)
site=Path(sys.prefix)/'Lib/site-packages'
rt=root/'runtime'
rt.mkdir(exist_ok=True)
for p in [py/'python.exe',py/'LICENSE.txt',*py.glob('*.dll'),*site.glob('_cffi_backend*.pyd'),site/'typing_extensions.py',site/'soundfile.py',site/'_soundfile.py']:shutil.copy2(p,rt)
for p in [py/'Lib',py/'DLLs',site/'numpy',site/'numpy.libs',site/'_soundfile_data',site/'cffi',*site.glob('numpy-*.dist-info'),*site.glob('soundfile-*.dist-info'),*site.glob('typing_extensions-*.dist-info'),*site.glob('cffi-*.dist-info')]:
    shutil.copytree(p,rt/p.name,dirs_exist_ok=True,ignore=shutil.ignore_patterns('site-packages','__pycache__','test','tests','idlelib','tkinter','ensurepip','turtledemo','*.pyc'))
(rt/'python312._pth').write_text('.\nLib\nDLLs\n..\n')
lic_dir=root/'THIRD_PARTY_LICENSES'
lic_dir.mkdir(exist_ok=True)
for p in Path('bin/_downloads/flac').rglob('COPYING.*'):shutil.copy2(p,lic_dir/('FLAC_'+p.name))
if (py/'LICENSE.txt').exists():shutil.copy2(py/'LICENSE.txt',lic_dir/'PYTHON_LICENSE.txt')
for dist in site.glob('*.dist-info'):
    if any(dist.name.startswith(k) for k in ('numpy-','soundfile-','cffi-','typing_extensions-')):
        for lf in dist.rglob('LICENSE*'):
            if lf.is_file(): shutil.copy2(lf, lic_dir/(dist.name.split('-')[0].upper()+'_'+lf.name))


