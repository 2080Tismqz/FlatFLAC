"""Exercise the actual PyQt6 event loop, child CLI, native kernels and FLAC verifier."""
from pathlib import Path
import sys,tempfile,time,hashlib,os
import numpy as np
import soundfile as sf
from PyQt6.QtCore import QSettings
from PyQt6.QtWidgets import QApplication,QMessageBox
base=Path(sys.argv[1]).resolve()
sys.path.insert(0,str(base))
from cli import flatflac_gui as gui
from flatflac import build_parser
app=QApplication([])
app.setStyle('Fusion')
with tempfile.TemporaryDirectory() as tmp:
    d=Path(tmp)
    gui.QSettings=lambda *args:QSettings(str(d/'settings.ini'),QSettings.Format.IniFormat)
    gui.music_directory=lambda:d/'Music'
    w=gui.FlatFLACWindow()
    w.lang='zh';w._apply_lang()
    w.ensurePolished()
    errors=[]
    QMessageBox.warning=lambda *args:errors.append(args[-1])
    QMessageBox.question=lambda *args:QMessageBox.StandardButton.No
    def execute(src,dest,stop=False):
        w.edit_input.setText(str(src))
        w.edit_output.setText(str(dest))
        ns=build_parser().parse_args(w._build_cli_args())
        assert ns.json
        w.btn_start.click()
        assert w.worker is not None and not w.grp_io.isEnabled(),errors
        if stop:w.btn_cancel.click()
        limit=time.monotonic()+90
        while w.worker is not None:
            app.processEvents()
            assert time.monotonic()<limit,'timeout'
            time.sleep(.01)
        print(w.lbl_status.text(),flush=True)
        if stop:
            assert not dest.exists()
            return
        assert w.results,w.txt_log.toPlainText()
        return w.results[-1]
    def good(r):
        assert r['status']=='ok',r
        x,fs=sf.read(r['source']);y,fy=sf.read(r['output'])
        assert fs==fy and x.shape==y.shape
        if not r['exact']:
            snr=10*np.log10((x*x).sum()/((x-y)**2).sum())
            assert abs(snr-r['snr_db'])<1e-6
            if r['target_snr_db'] and not r['capped_by_max_bitrate']:assert snr>=r['target_snr_db']-.0001
        else:assert np.array_equal(x,y)
        print(r['backend'],r['kbps'],r['snr_db'],flush=True)
    folder=d/'录音 01';folder.mkdir();sub=folder/'album';sub.mkdir()
    src=folder/'A 音楽.wav'
    signal=np.random.default_rng(172).normal(0,.06,(88207,2))
    signal[:25000]*=.003
    sf.write(str(src),signal,44100,subtype='PCM_16')
    sf.write(str(sub/'B.flac'),signal[:,0],48000,subtype='PCM_24')
    w.cmb_backend.setCurrentIndex(w.cmb_backend.findData('cpu'))
    w.rb_auto.setChecked(True)
    target=d/'a out.flac'
    good(execute(src,target))
    w.rb_snr.setChecked(True)
    g=d/'b.flac'
    good(execute(src,g))
    assert np.array_equal(sf.read(str(target),dtype='int32')[0],sf.read(str(g),dtype='int32')[0])
    w.rb_bitrate.setChecked(True)
    w.spn_bitrate.setValue(64)
    refused=d/'refused.flac'
    assert execute(src,refused)['exit_code']==3 and not refused.exists()
    w.spn_bitrate.setValue(600)
    w.chk_trace.setChecked(True)
    r=execute(src,d/'c.flac');good(r)
    assert r['kbps']<=600.01 and 'trace' in r
    before=g.read_bytes()
    assert w.chk_auto_rename.isChecked()
    good(execute(src,g))
    assert (d/'b (1).flac').exists() and before==g.read_bytes()
    good(execute(src,''))
    default=d/'Music'/(src.stem+'.flac')
    assert default.is_file()
    good(execute(src,''))
    assert default.with_name(src.stem+' (1).flac').exists()
    original=d/'Music'/'original.flac'
    sf.write(original,signal,44100,subtype='PCM_16')
    untouched=original.read_bytes()
    good(execute(original,''))
    assert (d/'Music'/'original (1).flac').exists() and original.read_bytes()==untouched
    w.chk_auto_rename.setChecked(False)
    assert 'error' in execute(src,g)
    assert before==g.read_bytes()
    w.chk_force.setChecked(True);w.btn_start.click()
    assert w.worker is None and before==g.read_bytes()
    w.chk_force.setChecked(False)
    w.chk_trace.setChecked(False)
    w.chk_dry_run.setChecked(True)
    dry=d/'dry.flac'
    assert execute(src,dry)['status']=='dry_run' and not dry.exists()
    w.chk_dry_run.setChecked(False)
    execute(src,d/'stop.flac',True)
    w._toggle_lang()
    w.rb_auto.setChecked(True)
    w.chk_recursive.setChecked(True)
    w.spn_jobs.setValue(2)
    dest=d/'export'
    execute(folder,dest)
    assert len(w.results)==2,w.results
    for r in w.results:good(r)
    if len(sys.argv)>2:
        w._toggle_lang()
        w.edit_input.setText('D:/Music/Album')
        w.edit_output.setText('D:/Music/Export')
        w.lbl_status.setText('已编码 2 项  ·  仅检查 0 项  ·  跳过 0 项')
        w.grab().save(sys.argv[2])
    w.chk_auto_rename.setChecked(True)
    w.chk_skip_existing.setChecked(True)
    execute(folder,dest)
    assert all(r['status']=='skipped_existing' for r in w.results)
    w.chk_skip_existing.setChecked(False)
    both=d/'batch'
    both.mkdir()
    sf.write(both/'song.wav',signal,44100,subtype='PCM_16')
    sf.write(both/'song.flac',signal,44100,subtype='PCM_16')
    execute(both,'')
    assert len(w.results)==2
    for r in w.results:good(r)
    assert {p.name for p in (d/'Music'/'batch').glob('*.flac')}=={'song.flac','song (1).flac'}
    w.chk_recursive.setChecked(False)
    w.cmb_backend.setCurrentIndex(max(0,w.cmb_backend.findData('auto')))
    good(execute(src,d/'default.flac'))
    for bits, audio in [(16,signal[:,0]), (24,signal)]:
        hi=d/f'hi{bits}.flac'
        sf.write(hi,audio,96000,subtype=f'PCM_{bits}')
        result=d/f'result{bits}.flac'
        good(execute(hi,result))
        assert sf.info(result).subtype==f'PCM_{bits}'
    w.chk_max_br.setChecked(True);w.spn_max_br.setValue(600)
    r=execute(src,d/'limited.flac');good(r)
    assert r['capped_by_max_bitrate'] and r['kbps']<=600.01
    assert not errors
    w.close()
    print('GUI QA PASSED')

