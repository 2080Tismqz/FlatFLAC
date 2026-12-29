"""Exercise GUI controls without starting a conversion or replacing source files."""
import os
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cli"))
import flatflac_gui as gui
from PyQt6.QtCore import Qt

def run():
    app = gui.QApplication([])
    app.setStyleSheet(gui.QSS)
    win = gui.FlatFlacWindow()
    win.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
    win.show()
    win.btn_adv.click()
    for _ in range(2):
        win.resize(880, 610)
        win.preset_btns[4].click()
        win.spin_br.setValue(3200)
        win.spin_jobs.setValue(16)
        win.spin_workers.setValue(32)
        app.processEvents()
        assert win.step_br.geometry().right() < win.btn_compat.geometry().left()
        for tab_btn in (win.btn_tab_enc, win.btn_tab_ds, win.btn_tab_an):
            assert tab_btn.width() >= tab_btn.fontMetrics().horizontalAdvance(tab_btn.text()) + 18, (tab_btn.text(), tab_btn.width())
        seg_x0 = win.seg_wrap.geometry().x()
        win._switch_page(1)
        app.processEvents()
        assert win.seg_wrap.geometry().x() == seg_x0, "Header tab bar shifted when hiding Advanced button!"
        win._switch_page(0)
        app.processEvents()
        for spin in [win.spin_br, win.spin_jobs, win.spin_workers]:
            assert spin.lineEdit().width() >= spin.fontMetrics().horizontalAdvance(spin.text()) + 4
        win.step_workers.minus.click()
        assert win.spin_workers.value() == 31 and "31" in win._mode_flags()
        win.chk_force.click()
        assert "--force" in win._mode_flags() and "--skip-existing" not in win._mode_flags()
        win.chk_skip.click()
        assert "--force" not in win._mode_flags() and "--skip-existing" in win._mode_flags()
        win.preset_btns[3].click()
        win.chk_max_br.click()
        win.spin_max_br.setValue(3200)
        assert "--max-bitrate" in win._mode_flags() and win.txt_cmd.cursorPosition() == 0
        win.hw_devices = {"vulkan": ["V0", "V1"], "opencl": ["C0"]}
        win.btn_hw_gpu.click()
        win.btn_api_vk.click()
        win.cmb_gpu_dev.setCurrentIndex(1)
        assert win.cmb_gpu_dev.currentIndex() == 1 and "--device" in win._mode_flags()
        assert win.cmb_gpu_dev.isEnabled()
        win.btn_hw_auto.click()
        assert not win.cmb_gpu_dev.isEnabled() and win.cmb_gpu_dev.currentIndex() == 0
        assert "--device" not in win._mode_flags() and "--backend" not in win._mode_flags()
        win.btn_hw_gpu.click()
        win.btn_api_cl.click()
        assert win.cmb_gpu_dev.currentIndex() == 0 and "--device" not in win._mode_flags()
        win.btn_hw_auto.click()
        win._toggle_lang()
    with TemporaryDirectory() as folder:
        src = Path(folder) / ("歌 名 " * 15 + ".flac")
        src.touch()
        win._add_paths([src])
        assert win.txt_cmd.cursorPosition() == 0 and str(src) in win._full_command
        assert "--in-place" not in win._full_command
        assert "--force" not in win._full_command
    win.close()
    print("GUI layout, command and device checks passed")

if __name__ == "__main__":
    run()


