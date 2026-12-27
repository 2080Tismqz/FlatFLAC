"""GUI/CLI integration with synthetic audio. No real library or user output is modified."""
from pathlib import Path
import tempfile, sys, os, time, json, subprocess
from unittest.mock import patch
from PyQt6.QtTest import QTest
import numpy as np
import soundfile as sf
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cli"))
import flatflac_gui as gui
from PyQt6.QtCore import Qt, QTimer

def run():
    app = gui.QApplication([])
    app.setStyleSheet(gui.QSS)
    win = gui.FlatFlacWindow()
    win.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
    win.show()
    win.btn_adv.click()
    win.cli_bin = Path(sys.argv[1]).resolve()
    assert win.cli_bin.is_file()
    win.btn_hw_cpu.click()
    win.spin_workers.setValue(5)
    win.spin_jobs.setValue(2)
    win.preset_btns[3].click()
    win.spin_snr.setValue(25)
    assert win.spin_snr.value() == 30.79
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        src = d / "album"
        dest = d / "dest"
        dest.mkdir()
        rng = np.random.default_rng(140)
        xs = rng.integers(-11000,11000,(48000*8,2),dtype=np.int16)
        paths = []
        for folder in ["a","b","c","d"]:
            f = src / folder / "相同 名称.wav"
            f.parent.mkdir(parents=True)
            sf.write(f,xs,48000)
            paths.append(f)
        win._add_paths([src])
        assert len(win.queue_items)==4
        assert win._resolve_dst(paths[0])==src/"flatflac_output/a/相同 名称.flac"
        win.chk_all.click()
        assert win._checked_rows()==[0,1,2,3]
        win.chk_all.click()
        for row in [0,2]:
            win.table.item(row,0).setCheckState(Qt.CheckState.Checked)
        win.btn_remove.click()
        assert win.queue_items==paths[1::2] and all(p.is_file() for p in paths)
        # Exercise the real signal after removing rows. Never open a system window in tests.
        app.processEvents()
        cell=win.table.visualItemRect(win.table.item(0,0)).center()
        with patch.object(gui.subprocess,"Popen") as launch, patch.object(gui.QDesktopServices,"openUrl",return_value=True) as folder:
            QTest.mouseClick(win.table.viewport(),Qt.MouseButton.LeftButton,pos=cell)
            QTest.mouseDClick(win.table.viewport(),Qt.MouseButton.LeftButton,pos=cell)
            app.processEvents()
            if os.name=="nt" or sys.platform=="darwin":
                assert launch.call_count==1 and launch.call_args.args[0][-1]==str(paths[1])
            else:
                assert folder.call_count==1 and Path(folder.call_args.args[0].toLocalFile())==paths[1].parent
            win._reveal_source(-1,0)
            assert launch.call_count+folder.call_count==1
        win._clear_queue()
        win._add_paths(paths)
        win.custom_out_dir=dest
        win._refresh_out_label()
        win.btn_reset_out.click()
        assert win._resolve_dst(paths[0])==paths[0].parent/"flatflac_output/相同 名称.flac"
        win.custom_out_dir=dest
        win._refresh_out_label()
        sentinel=dest/"相同 名称.flac"
        sentinel.write_bytes(b"original")
        gap=dest/"相同 名称 (2).flac"
        gap.write_bytes(b"keep")
        tasks,names=win._plan()
        assert [t.dst.stem[-3:] for t in tasks]==['(1)','(3)','(4)','(5)']
        win.chk_skip.setChecked(True)
        assert all(t.skip for t in win._plan()[0])
        win.chk_skip.setChecked(False)
        assert win._slots()==[3,2]
        def respond(accept):
            box=app.activeModalWidget()
            assert isinstance(box,gui.QMessageBox) and "(5)" in box.detailedText()
            details=next(b for b in box.buttons() if box.buttonRole(b)==gui.QMessageBox.ButtonRole.ActionRole)
            labels=("显示详情","收起详情") if win.lang=="zh" else ("Show details","Hide details")
            assert details.text()==labels[0]
            details.click()
            assert details.text()==labels[1]
            details.click()
            assert details.text()==labels[0]
            box.done(int(gui.QMessageBox.StandardButton.Ok if accept else gui.QMessageBox.StandardButton.Cancel))
        QTimer.singleShot(50,lambda: respond(False))
        win._on_start_stop()
        assert not win._busy and len(list(dest.iterdir()))==2
        QTimer.singleShot(50,lambda: respond(True))
        win._on_start_stop()
        results=[]; peak=0; simultaneous=False
        win.worker.row_done.connect(lambda i, r: results.append(r))
        deadline=time.monotonic()+60
        while win._busy and time.monotonic()<deadline:
            app.processEvents()
            with win.worker.lock:
                alive=len([p for p in win.worker.processes if p.poll() is None])
            if alive>=2 and len(win._active)>=2:
                simultaneous=True
                if not peak and os.getenv("QUEUE_CAPTURE"):
                    win.grab().scaledToWidth(980, Qt.TransformationMode.SmoothTransformation).save(os.environ["QUEUE_CAPTURE"])
                peak=max(peak,alive)
            time.sleep(.01)
        assert not win._busy and simultaneous and peak==2
        assert len(results)==4 and all(z["verified"] and not z["t_viol_samples"] for z in results),results
        assert {z["workers"] for z in results}=={2,3}
        assert win.run_stats["ok"]==4
        for task in tasks:
            before, after = task.src.stat().st_size, task.dst.stat().st_size
            item=win.table.item(task.row,1)
            assert item.text()==gui.size_pair(before,after)
            assert item.toolTip()==gui.size_details(before,after)
        assert gui.size_pair(win.run_stats["orig_b"],win.run_stats["out_b"]) in win.lbl_status.text()
        assert gui.size_pair(1048576*2,1048576)=="2.00 → 1.00 MiB"
        assert gui.size_pair(1048576,1024)=="1.00 MiB → 1.0 KiB"
        assert gui.budget_tooltip({"budget_bytes":0,"core_bytes":1},"en")==""
        for lang in ["zh","en"]:
            tip=gui.budget_tooltip({"core_bytes":11118994,"budget_bytes":11119019,"repair_excess_bytes":18},lang)
            assert "11,118,994" in tip and "11,119,019" in tip and "25" in tip and "18" in tip
        assert sentinel.read_bytes()==b"original" and gap.read_bytes()==b"keep"
        assert all(sf.info(t.dst).frames==len(xs) for t in tasks)
        win._clear_queue()
        win._add_paths([src])
        win.custom_out_dir=d/"stop"
        win._on_start_stop()
        deadline=time.monotonic()+10
        while not win._active and win._busy and time.monotonic()<deadline:
            app.processEvents()
            time.sleep(.01)
        win._on_start_stop()
        while win._busy and time.monotonic()<deadline:
            app.processEvents()
            time.sleep(.01)
        assert not win.worker.processes and not win._busy and win.worker.cancelled.is_set()
        assert all(p.is_file() for p in paths)
        p=subprocess.run([str(win.cli_bin),str(src),"-o",str(d/"cli"),"-r","-j","8","-w","2","--backend","cpu","--snr","30.79","--json","--verify"],capture_output=True,timeout=80,check=True)
        rows=[json.loads(l) for l in p.stdout.splitlines()]
        assert len(rows)==4 and all(r["workers"]==1 and r["verified"] for r in rows)
        print("PASS: two simultaneous processes, 5 workers split 3+2, all four collision outputs verified, cancellation, reset, queue-only removal and CLI -j8 -w2.")
    win.close()

if __name__=="__main__":
    run()

