from pathlib import Path
import sys,subprocess,hashlib,zipfile,shutil
ROOT=Path(__file__).resolve().parents[1]
def copy(p,d):
    d.parent.mkdir(parents=True,exist_ok=True)
    shutil.copy2(p,d)
def windows(base,dest):
    wheel=Path(sys.prefix)/'Lib/site-packages'
    py=Path(sys.base_prefix)
    z=Path(base)/'flatflac-1.1.2-win64.zip'
    assert hashlib.sha256(z.read_bytes()).hexdigest()=='c04ec6444d6f8445dd626b374b3c200bc22b2741faaae044dad22679ac9acfac'
    assert sys.version_info[:2]==(3,12)
    dest.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(z) as src:
        for name in src.namelist():
            rel=Path(name).relative_to('flatflac-1.1.2-win64')
            if name.endswith('/'):continue
            p=dest/rel
            p.parent.mkdir(parents=True,exist_ok=True)
            p.write_bytes(src.read(name))
    rt=dest/'runtime'
    copy(py/'pythonw.exe',rt/'pythonw.exe')
    for pat in ['__init__.py','QtCore.pyd','QtGui.pyd','QtWidgets.pyd','sip*.pyd',
                'Qt6/bin/Qt6Core.dll','Qt6/bin/Qt6Gui.dll','Qt6/bin/Qt6Widgets.dll',
                'Qt6/bin/msvcp*.dll','Qt6/bin/vcruntime*.dll','Qt6/bin/concrt*.dll',
                'Qt6/plugins/platforms/qwindows.dll','Qt6/plugins/platforms/qoffscreen.dll',
                'Qt6/plugins/styles/*.dll','Qt6/plugins/imageformats/qico.dll','Qt6/translations/qtbase_zh_CN.qm']:
        for p in (wheel/'PyQt6').glob(pat):copy(p,rt/p.relative_to(wheel))
    for p in wheel.glob('pyqt6*.dist-info'):
        for x in p.rglob('*'):
            if x.is_file() and ('license' in str(x).lower() or x.name=='METADATA'): copy(x,rt/x.relative_to(wheel))
    subprocess.run([sys.executable,'-m','ziglang','cc','-O2','-march=baseline','-Wl,--subsystem,windows','-municode','-s',str(ROOT/'cli/gui_launcher.c'),'-o',str(dest/'FlatFLAC-GUI.exe')],check=True)
    b=(dest/'FlatFLAC-GUI.exe').read_bytes()
    assert b[int.from_bytes(b[60:64],'little')+92]==2, 'Expected Windows GUI subsystem'
def overlay(dest):
    for rel in ['src/v11_engine.py','src/s20.py','src/flac_pack.py','cli/flatflac_gui.py','FlatFLAC-GUI.pyw','cli/GUI.md']:
        copy(ROOT/rel,dest/rel)
    (dest/'cli/__init__.py').touch()
    copy(ROOT/'cli/CHANGELOG.md',dest/'CHANGELOG.md')
    copy(ROOT/'cli/README.md',dest/'README.md')
    copy(ROOT/'cli/flatflac.py',dest/'flatflac.py')
if __name__=='__main__':
    dest=Path(sys.argv[2]).resolve()
    if '--overlay' not in sys.argv:windows(sys.argv[1],dest)
    overlay(dest)
