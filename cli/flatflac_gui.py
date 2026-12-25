#!/usr/bin/env python3
"""FlatFLAC 1.3.0 — Minimalist Cross-Platform Desktop GUI (Windows / Linux / macOS)
Drives the native C11 `flatflac` binary (CPU AVX2+FMA3 / Vulkan 1.1 / OpenCL 1.2 + --compat + --analyze).
Design language: Deep Obsidian (#0B0E14) + Electric Cyan (#19D3EE), aligned with the FlatFLAC 1.3.0 icon.
"""
from __future__ import annotations

import json
import os
import platform
import shlex
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from PyQt6.QtCore import QSize, Qt, QThread, QTimer, pyqtSignal
from PyQt6.QtGui import QAction, QColor, QDragEnterEvent, QDropEvent, QFont, QIcon, QPixmap
from PyQt6.QtWidgets import (
    QApplication,
    QButtonGroup,
    QCheckBox,
    QComboBox,
    QDoubleSpinBox,
    QFileDialog,
    QFrame,
    QGridLayout,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QLineEdit,
    QMainWindow,
    QPushButton,
    QProgressBar,
    QSpinBox,
    QStackedWidget,
    QTableWidget,
    QTableWidgetItem,
    QVBoxLayout,
    QWidget,
)

VERSION = "1.3.0"
AUDIO_EXTS = {".flac", ".wav", ".aiff", ".aif"}

# =============================================================================
# Bilingual Copy (ZH / EN)
# =============================================================================
I18N = {
    "zh": {
        "tab_encode": "压缩",
        "tab_analyze": "极速质检",
        "advanced": "高级",
        "drop_title": "拖入 FLAC / WAV / AIFF 文件或文件夹",
        "drop_sub": "原生 C11 引擎 · 100% 标准 RFC 9639 FLAC · 零 Python 编解码开销",
        "add_files": "+ 添加文件",
        "add_folder": "+ 添加文件夹",
        "clear": "清空",
        "out_auto": "输出：自动子目录 (flatflac_out)",
        "out_inplace": "输出：原地替换源文件",
        "out_custom": "输出：",
        "choose_out": "更改目录",
        "preset_compact": "紧凑 50dB",
        "preset_balanced": "平衡 55dB",
        "preset_quality": "高保真 60dB",
        "preset_snr": "自定义 SNR",
        "preset_bitrate": "指定码率",
        "backend": "加速器",
        "be_auto": "自动 Auto",
        "be_cpu": "CPU (AVX2)",
        "be_gpu": "显卡 GPU",
        "be_vulkan": "显卡 · Vulkan",
        "be_opencl": "显卡 · OpenCL",
        "gpu_api": "接口",
        "gpu_dev": "显卡",
        "gpu_none": "未检测到可用显卡",
        "compat": "兼容 (2048)",
        "compat_tip": "关闭变长块算法，输出 blocking_strategy=0 固定 2048 块长，适配老旧车机与硬件播放器",
        "verify": "编码后核验",
        "verify_tip": "进程内 libFLAC CRC/MD5 解码 + 8 线程 AVX2 失真与削波审计（约 0.3s）",
        "max_br": "码率封顶 (kbps)",
        "jobs": "文件并发 (-j)",
        "workers": "每轨线程 (-w)",
        "device": "GPU 编号",
        "recursive": "递归子目录 (-r)",
        "keep_smaller": "不降体积则保留原曲",
        "skip_existing": "跳过已存在",
        "force": "强制覆盖 / 允许二次压缩",
        "dry_run": "仅校验不写入",
        "no_meta": "剥离元数据/封面",
        "no_tag": "不写 ENCODER 标签",
        "copy_cmd": "复制命令",
        "copied": "已复制",
        "start": "开始压缩",
        "stop": "停止",
        "open_out": "打开输出",
        "ready": "就绪 · 拖入音频文件或文件夹即可开始",
        "running": "正在处理 {done}/{tot}…",
        "done_summary": "完成 {ok}/{tot} · 节省 {saved} ({pct:.1f}%) · 均值 {rt:.1f}× RT",
        "col_file": "文件 / 文件夹",
        "col_size": "原体积",
        "col_br": "输出码率",
        "col_snr": "SNR",
        "col_speed": "速度",
        "col_status": "状态",
        "st_wait": "等待中",
        "st_run": "编码中…",
        "st_ok": "完成",
        "st_skip": "已跳过",
        "st_dry": "已扫描",
        "st_err": "失败",
        "an_title": "多线程 AVX2+FMA3 极速失真与合规质检",
        "an_sub": "毫秒级校验整曲 SNR、弱段 P01/P10、新增削波与 T_ijh 单样本硬边界",
        "an_enc": "待测文件 (Encoded)",
        "an_ref": "无损原曲 (Reference)",
        "an_pick": "浏览…",
        "an_run": "AVX2 极速对比",
        "an_running": "正在解码与审计…",
        "kpi_snr": "整曲 SNR",
        "kpi_p01": "弱段 P01 / P10",
        "kpi_seg": "分段 SegSNR",
        "kpi_save": "体积与码率",
        "kpi_safe": "安全与 MD5 合规",
        "kpi_speed": "AVX2 审计耗时",
        "no_cli": "未找到原生 flatflac 可执行文件，请将其放在同目录或 PATH 中。",
    },
    "en": {
        "tab_encode": "Encode",
        "tab_analyze": "Analyze",
        "advanced": "Advanced",
        "drop_title": "Drop FLAC / WAV / AIFF files or folders here",
        "drop_sub": "Native C11 Engine · 100% Standard RFC 9639 FLAC · Zero-Python Core",
        "add_files": "+ Add Files",
        "add_folder": "+ Add Folder",
        "clear": "Clear",
        "out_auto": "Output: subfolder (flatflac_out)",
        "out_inplace": "Output: replace source in-place",
        "out_custom": "Output: ",
        "choose_out": "Change",
        "preset_compact": "Compact 50dB",
        "preset_balanced": "Balanced 55dB",
        "preset_quality": "Quality 60dB",
        "preset_snr": "Custom SNR",
        "preset_bitrate": "Bitrate",
        "backend": "Device",
        "be_auto": "Auto",
        "be_cpu": "CPU (AVX2)",
        "be_gpu": "GPU",
        "be_vulkan": "GPU · Vulkan",
        "be_opencl": "GPU · OpenCL",
        "gpu_api": "API",
        "gpu_dev": "GPU",
        "gpu_none": "No GPU detected",
        "compat": "Compat (2048)",
        "compat_tip": "Disable variable-blocksize framing; emit strict blocking_strategy=0 fixed 2048 blocks for legacy players",
        "verify": "Verify",
        "verify_tip": "In-process libFLAC CRC/MD5 decode + 8-thread AVX2 distortion & clip audit (~0.3s)",
        "max_br": "Max Bitrate (kbps)",
        "jobs": "Batch Jobs (-j)",
        "workers": "Threads (-w)",
        "device": "GPU Index",
        "recursive": "Recursive (-r)",
        "keep_smaller": "Keep smaller original",
        "skip_existing": "Skip existing",
        "force": "Force / allow re-encode",
        "dry_run": "Dry run",
        "no_meta": "Strip metadata",
        "no_tag": "No ENCODER tag",
        "copy_cmd": "Copy CLI",
        "copied": "Copied",
        "start": "Start Encoding",
        "stop": "Stop",
        "open_out": "Open Output",
        "ready": "Ready · Drop audio files or folders to begin",
        "running": "Processing {done}/{tot}…",
        "done_summary": "Done {ok}/{tot} · Saved {saved} ({pct:.1f}%) · Mean {rt:.1f}× RT",
        "col_file": "File / Folder",
        "col_size": "Input",
        "col_br": "Bitrate",
        "col_snr": "SNR",
        "col_speed": "Speed",
        "col_status": "Status",
        "st_wait": "Queued",
        "st_run": "Encoding…",
        "st_ok": "Done",
        "st_skip": "Skipped",
        "st_dry": "Checked",
        "st_err": "Failed",
        "an_title": "Multi-Threaded AVX2+FMA3 Distortion & Compliance Auditor",
        "an_sub": "Millisecond-speed check of SNR, P01/P10, new clips, MD5, and per-sample T_ijh hard bounds",
        "an_enc": "Encoded File",
        "an_ref": "Reference Lossless",
        "an_pick": "Browse…",
        "an_run": "Run AVX2 Audit",
        "an_running": "Decoding & auditing…",
        "kpi_snr": "Whole-Track SNR",
        "kpi_p01": "Weak P01 / P10",
        "kpi_seg": "Segmental SNR",
        "kpi_save": "Size & Bitrate",
        "kpi_safe": "Compliance & MD5",
        "kpi_speed": "AVX2 Audit Speed",
        "no_cli": "Native flatflac binary not found beside GUI or in PATH.",
    },
}

# =============================================================================
# Obsidian + Electric Cyan QSS Theme (Matches FlatFLAC 1.3.0 Icon)
# =============================================================================
QSS = """
QMainWindow, QWidget#root {
    background-color: #0B0E14;
    color: #F3F6FA;
    font-family: "Segoe UI Variable", "Segoe UI", "Microsoft YaHei UI", "PingFang SC", "Noto Sans CJK SC", sans-serif;
    font-size: 13px;
}
QLabel { color: #E8EDF5; background: transparent; }
QLabel#brandTitle { font-size: 17px; font-weight: 700; color: #FFFFFF; letter-spacing: 0.3px; }
QLabel#verPill {
    background-color: rgba(25, 211, 238, 0.14);
    color: #22D3EE;
    border: 1px solid rgba(25, 211, 238, 0.35);
    border-radius: 9px;
    padding: 1px 8px;
    font-size: 11px;
    font-weight: 700;
}
QLabel#engineChip { color: #7C889B; font-size: 11px; }
QLabel#muted { color: #8B96A8; font-size: 12px; }
QLabel#dropTitle { font-size: 16px; font-weight: 600; color: #F3F6FA; }
QLabel#dropSub { font-size: 12px; color: #7E8A9E; }
QLabel#kpiLabel { font-size: 11px; color: #8B96A8; font-weight: 600; }
QLabel#kpiValue { font-size: 20px; color: #FFFFFF; font-weight: 700; }
QLabel#kpiSub { font-size: 11px; color: #22D3EE; }

QFrame#card, QFrame#drawer, QFrame#kpiCard {
    background-color: #121720;
    border: 1px solid #1E2736;
    border-radius: 12px;
}
QFrame#dropZone {
    background-color: #10151E;
    border: 1.5px dashed #263348;
    border-radius: 12px;
}
QFrame#dropZone[dragging="true"] {
    background-color: rgba(25, 211, 238, 0.08);
    border: 1.5px dashed #19D3EE;
}
QFrame#segWrap {
    background-color: #121720;
    border: 1px solid #1E2736;
    border-radius: 10px;
}

QPushButton {
    background-color: #19212E;
    color: #E2E8F0;
    border: 1px solid #263245;
    border-radius: 8px;
    padding: 6px 13px;
    font-weight: 500;
}
QPushButton:hover { background-color: #212C3D; border-color: #34455E; }
QPushButton:pressed { background-color: #141B26; }
QPushButton:disabled { color: #525E70; background-color: #121720; border-color: #1B2230; }

QPushButton#primaryBtn {
    background-color: #19D3EE;
    color: #061218;
    border: none;
    border-radius: 9px;
    padding: 8px 22px;
    font-size: 13.5px;
    font-weight: 700;
}
QPushButton#primaryBtn:hover { background-color: #3BE0F8; }
QPushButton#primaryBtn:pressed { background-color: #0EB8D1; }
QPushButton#primaryBtn:disabled { background-color: #1D3540; color: #5B7985; }

QPushButton#stopBtn {
    background-color: #F43F5E;
    color: #FFFFFF;
    border: none;
    border-radius: 9px;
    padding: 8px 22px;
    font-size: 13.5px;
    font-weight: 700;
}
QPushButton#stopBtn:hover { background-color: #FB5A75; }

QPushButton#segBtn {
    background: transparent;
    border: none;
    border-radius: 7px;
    padding: 5px 14px;
    color: #8B96A8;
    font-weight: 600;
}
QPushButton#segBtn:hover { color: #E2E8F0; }
QPushButton#segBtn:checked {
    background-color: #1E2A3B;
    color: #22D3EE;
}

QPushButton#pillBtn {
    background-color: #141A24;
    border: 1px solid #232E40;
    border-radius: 8px;
    padding: 5px 11px;
    color: #9BA7B8;
    font-size: 12px;
    font-weight: 600;
}
QPushButton#pillBtn:hover { border-color: #344762; color: #E2E8F0; }
QPushButton#pillBtn:checked {
    background-color: rgba(25, 211, 238, 0.14);
    border: 1px solid #19D3EE;
    color: #22D3EE;
}

QPushButton#ghostBtn {
    background: transparent;
    border: 1px solid #222C3D;
    border-radius: 8px;
    padding: 5px 10px;
    color: #9AA6B8;
    font-size: 12px;
}
QPushButton#ghostBtn:hover { color: #FFFFFF; border-color: #3A4B66; background-color: #161E2B; }
QPushButton#ghostBtn:checked { color: #22D3EE; border-color: #19D3EE; background-color: rgba(25, 211, 238, 0.10); }

QComboBox, QSpinBox, QDoubleSpinBox, QLineEdit {
    background-color: #0F141C;
    color: #F1F5F9;
    border: 1px solid #253042;
    border-radius: 7px;
    padding: 4px 9px;
    min-height: 24px;
}
QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QLineEdit:focus { border-color: #19D3EE; }
QComboBox::drop-down { border: none; width: 20px; }
QComboBox QAbstractItemView {
    background-color: #131924;
    color: #F1F5F9;
    selection-background-color: rgba(25, 211, 238, 0.22);
    selection-color: #22D3EE;
    border: 1px solid #253042;
}

QCheckBox { color: #C4CEDC; spacing: 6px; font-size: 12px; }
QCheckBox::indicator {
    width: 15px; height: 15px; border-radius: 4px;
    border: 1px solid #35445C; background-color: #0F141C;
}
QCheckBox::indicator:checked { background-color: #19D3EE; border-color: #19D3EE; }

QTableWidget {
    background-color: transparent;
    border: none;
    gridline-color: #1B2331;
    color: #E2E8F0;
    selection-background-color: rgba(25, 211, 238, 0.12);
    selection-color: #FFFFFF;
    outline: 0;
}
QHeaderView::section {
    background-color: #10151E;
    color: #7E8A9E;
    border: none;
    border-bottom: 1px solid #1E2736;
    padding: 6px 8px;
    font-size: 11.5px;
    font-weight: 600;
}
QTableWidget::item { padding: 5px 8px; border-bottom: 1px solid #171E2B; }

QProgressBar {
    background-color: #161D29;
    border: none;
    border-radius: 3px;
    max-height: 5px;
    min-height: 5px;
}
QProgressBar::chunk {
    background-color: #19D3EE;
    border-radius: 3px;
}
QScrollBar:vertical { background: #0D1118; width: 8px; border-radius: 4px; }
QScrollBar::handle:vertical { background: #263245; border-radius: 4px; min-height: 24px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }
"""


# =============================================================================
# Helpers: Binary & Icon Discovery, Win11 Dark Title Bar
# =============================================================================
def _app_roots() -> list[Path]:
    roots: list[Path] = []
    if getattr(sys, "frozen", False):
        roots.append(Path(sys.executable).resolve().parent)
        meipass = getattr(sys, "_MEIPASS", None)
        if meipass:
            roots.append(Path(meipass))
    roots.append(Path(__file__).resolve().parent)
    return roots


def find_cli_binary() -> Optional[Path]:
    exe_name = "flatflac.exe" if os.name == "nt" else "flatflac"
    cands: list[Path] = []
    for r in _app_roots():
        cands.extend([
            r / exe_name,
            r / "dist" / ("win64" if os.name == "nt" else "linux-amd64") / exe_name,
            r.parent / exe_name,
        ])
    cands.extend([Path("/usr/bin/flatflac"), Path("/usr/local/bin/flatflac")])
    for c in cands:
        if c.is_file():
            return c
    w = shutil.which("flatflac")
    return Path(w) if w else None


def find_icon_path() -> Optional[Path]:
    cands: list[Path] = []
    for r in _app_roots():
        cands.extend([
            r / "assets" / "flatflac_256.png",
            r / "flatflac_256.png",
            r / "assets" / "flatflac.ico",
        ])
    cands.append(Path("/usr/share/icons/hicolor/256x256/apps/flatflac.png"))
    for c in cands:
        if c.is_file():
            return c
    return None


def enable_win_dark_titlebar(win: QMainWindow):
    if platform.system() != "Windows":
        return
    try:
        import ctypes
        hwnd = int(win.winId())
        val = ctypes.c_int(1)
        dwm = ctypes.windll.dwmapi
        # DWMWA_USE_IMMERSIVE_DARK_MODE = 20 (Win11 / Win10 20H1+), fallback 19
        if dwm.DwmSetWindowAttribute(hwnd, 20, ctypes.byref(val), ctypes.sizeof(val)) != 0:
            dwm.DwmSetWindowAttribute(hwnd, 19, ctypes.byref(val), ctypes.sizeof(val))
    except Exception:
        pass


def fmt_bytes(n: int) -> str:
    if n <= 0:
        return "—"
    if n < 1024 * 1024:
        return f"{n / 1024:.1f} KB"
    return f"{n / (1024 * 1024):.2f} MB"


def popen_kwargs() -> dict:
    kw: dict = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE, "text": True, "encoding": "utf-8", "errors": "replace"}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NO_WINDOW
    return kw


# =============================================================================
# Async Worker Threads (Zero UI Freeze, Real-Time NDJSON Streaming)
# =============================================================================
@dataclass
class QueueTask:
    row: int
    src: Path
    dst: Path
    is_dir: bool
    cmd: list[str]


class EncodeWorker(QThread):
    row_started = pyqtSignal(int)
    row_done = pyqtSignal(int, dict)
    all_finished = pyqtSignal(int, int)

    def __init__(self, tasks: list[QueueTask]):
        super().__init__()
        self.tasks = tasks
        self._stop = False
        self._proc: Optional[subprocess.Popen] = None

    def stop(self):
        self._stop = True
        if self._proc and self._proc.poll() is None:
            try:
                self._proc.terminate()
            except Exception:
                pass

    def run(self):
        ok_cnt = 0
        fail_cnt = 0
        for t in self.tasks:
            if self._stop:
                break
            self.row_started.emit(t.row)
            try:
                self._proc = subprocess.Popen(t.cmd, **popen_kwargs())
                last_obj = None
                objs = []
                assert self._proc.stdout is not None
                for line in self._proc.stdout:
                    s = line.strip()
                    if s.startswith("{") and s.endswith("}"):
                        try:
                            obj = json.loads(s)
                            objs.append(obj)
                            last_obj = obj
                        except Exception:
                            pass
                stderr_txt = self._proc.stderr.read() if self._proc.stderr else ""
                rc = self._proc.wait()
                self._proc = None
                if t.is_dir and objs:
                    ok_sub = sum(1 for o in objs if o.get("status") in ("ok", "skipped", "dry_run"))
                    tot_orig = sum(o.get("orig_bytes", 0) for o in objs)
                    tot_out = sum(o.get("out_bytes", 0) for o in objs)
                    rts = [o.get("total_rt", 0.0) for o in objs if o.get("total_rt", 0.0) > 0]
                    res = {
                        "status": "ok" if rc == 0 else "error",
                        "batch_ok": ok_sub,
                        "batch_tot": len(objs),
                        "orig_bytes": tot_orig,
                        "out_bytes": tot_out,
                        "total_rt": sum(rts) / len(rts) if rts else 0.0,
                        "error": stderr_txt.strip() if rc != 0 else "",
                    }
                elif last_obj:
                    res = last_obj
                    if rc != 0 and res.get("status") == "ok":
                        res["status"] = "error"
                        res["error"] = stderr_txt.strip() or f"exit {rc}"
                else:
                    res = {"status": "ok" if rc == 0 else "error", "error": stderr_txt.strip() or f"exit {rc}"}
            except Exception as e:
                res = {"status": "error", "error": str(e)}

            if res.get("status") in ("ok", "skipped", "dry_run"):
                ok_cnt += 1
            else:
                fail_cnt += 1
            self.row_done.emit(t.row, res)
        self.all_finished.emit(ok_cnt, fail_cnt)


class AnalyzeWorker(QThread):
    finished_json = pyqtSignal(dict)

    def __init__(self, cmd: list[str]):
        super().__init__()
        self.cmd = cmd

    def run(self):
        try:
            p = subprocess.run(self.cmd, **popen_kwargs())
            out = p.stdout.strip()
            if out.startswith("{"):
                self.finished_json.emit(json.loads(out))
            else:
                self.finished_json.emit({"status": "error", "error": p.stderr.strip() or f"exit {p.returncode}"})
        except Exception as e:
            self.finished_json.emit({"status": "error", "error": str(e)})


# =============================================================================
# Drop-Enabled Widgets
# =============================================================================
class DropFrame(QFrame):
    paths_dropped = pyqtSignal(list)

    def __init__(self, obj_name: str = "dropZone"):
        super().__init__()
        self.setObjectName(obj_name)
        self.setAcceptDrops(True)

    def dragEnterEvent(self, e: QDragEnterEvent):
        if e.mimeData().hasUrls():
            self.setProperty("dragging", True)
            self.style().polish(self)
            e.acceptProposedAction()

    def dragLeaveEvent(self, e):
        self.setProperty("dragging", False)
        self.style().polish(self)

    def dropEvent(self, e: QDropEvent):
        self.setProperty("dragging", False)
        self.style().polish(self)
        paths = [Path(u.toLocalFile()) for u in e.mimeData().urls() if u.isLocalFile()]
        if paths:
            self.paths_dropped.emit(paths)


class DropLineEdit(QLineEdit):
    def __init__(self):
        super().__init__()
        self.setAcceptDrops(True)

    def dragEnterEvent(self, e: QDragEnterEvent):
        if e.mimeData().hasUrls():
            e.acceptProposedAction()

    def dropEvent(self, e: QDropEvent):
        urls = [u.toLocalFile() for u in e.mimeData().urls() if u.isLocalFile()]
        if urls:
            self.setText(urls[0])


# =============================================================================
# Main FlatFLAC 1.3.0 Window
# =============================================================================
class FlatFlacWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.lang = "zh"
        self.cli_bin = find_cli_binary()
        self.icon_path = find_icon_path()
        self.hw_devices = self._probe_devices()
        self.queue_items: list[Path] = []
        self.custom_out_dir: Optional[Path] = None
        self.in_place = False
        self.last_out_dir: Optional[Path] = None
        self.worker: Optional[EncodeWorker] = None
        self.an_worker: Optional[AnalyzeWorker] = None
        self.run_stats = {"ok": 0, "done": 0, "tot": 0, "orig_b": 0, "out_b": 0, "rts": []}

        self.setWindowTitle(f"FlatFLAC {VERSION}")
        self.resize(980, 650)
        self.setMinimumSize(880, 560)
        if self.icon_path:
            self.setWindowIcon(QIcon(str(self.icon_path)))

        self._build_ui()
        self._apply_i18n()
        self._update_cmd_preview()
        enable_win_dark_titlebar(self)

    def _probe_devices(self) -> dict:
        default = {"cpu": "CPU (AVX2+FMA3)", "vulkan": [], "opencl": []}
        if not self.cli_bin:
            return default
        try:
            p = subprocess.run([str(self.cli_bin), "--list-devices"], timeout=4, **popen_kwargs())
            if p.returncode == 0 and p.stdout.strip().startswith("{"):
                return json.loads(p.stdout.strip())
        except Exception:
            pass
        return default

    def tr_s(self, key: str) -> str:
        return I18N[self.lang].get(key, key)

    def _build_ui(self):
        root = QWidget()
        root.setObjectName("root")
        self.setCentralWidget(root)
        main = QVBoxLayout(root)
        main.setContentsMargins(20, 16, 20, 16)
        main.setSpacing(12)

        # ---- 1. Top Header Bar ----
        hdr = QHBoxLayout()
        hdr.setSpacing(10)

        self.lbl_icon = QLabel()
        self.lbl_icon.setFixedSize(34, 34)
        if self.icon_path:
            pm = QPixmap(str(self.icon_path)).scaled(34, 34, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation)
            self.lbl_icon.setPixmap(pm)
        hdr.addWidget(self.lbl_icon)

        title_col = QVBoxLayout()
        title_col.setSpacing(1)
        title_row = QHBoxLayout()
        title_row.setSpacing(8)
        lbl_brand = QLabel("FlatFLAC")
        lbl_brand.setObjectName("brandTitle")
        lbl_ver = QLabel(f"v{VERSION}")
        lbl_ver.setObjectName("verPill")
        title_row.addWidget(lbl_brand)
        title_row.addWidget(lbl_ver)
        title_row.addStretch()
        self.lbl_engine = QLabel("C11 Native · AVX2 / Vulkan / OpenCL" if self.cli_bin else "CLI missing")
        self.lbl_engine.setObjectName("engineChip")
        title_col.addLayout(title_row)
        title_col.addWidget(self.lbl_engine)
        hdr.addLayout(title_col)

        hdr.addStretch()

        # Mode Switcher (Encode | Analyze)
        seg = QFrame()
        seg.setObjectName("segWrap")
        seg_l = QHBoxLayout(seg)
        seg_l.setContentsMargins(3, 3, 3, 3)
        seg_l.setSpacing(2)
        self.btn_tab_enc = QPushButton()
        self.btn_tab_enc.setObjectName("segBtn")
        self.btn_tab_enc.setCheckable(True)
        self.btn_tab_enc.setChecked(True)
        self.btn_tab_an = QPushButton()
        self.btn_tab_an.setObjectName("segBtn")
        self.btn_tab_an.setCheckable(True)
        self.tab_grp = QButtonGroup(self)
        self.tab_grp.addButton(self.btn_tab_enc, 0)
        self.tab_grp.addButton(self.btn_tab_an, 1)
        self.tab_grp.idClicked.connect(self._switch_page)
        seg_l.addWidget(self.btn_tab_enc)
        seg_l.addWidget(self.btn_tab_an)
        hdr.addWidget(seg)

        hdr.addStretch()

        self.btn_adv = QPushButton()
        self.btn_adv.setObjectName("ghostBtn")
        self.btn_adv.setCheckable(True)
        self.btn_adv.toggled.connect(self._toggle_advanced)
        hdr.addWidget(self.btn_adv)

        self.btn_lang = QPushButton("EN")
        self.btn_lang.setObjectName("ghostBtn")
        self.btn_lang.setFixedWidth(44)
        self.btn_lang.clicked.connect(self._toggle_lang)
        hdr.addWidget(self.btn_lang)

        main.addLayout(hdr)

        # ---- 2. Stacked Pages (0 = Encode, 1 = Analyze) ----
        self.stack = QStackedWidget()
        main.addWidget(self.stack, 1)

        # === PAGE 0: ENCODE ===
        p_enc = QWidget()
        el = QVBoxLayout(p_enc)
        el.setContentsMargins(0, 0, 0, 0)
        el.setSpacing(10)

        # Dropzone / Queue Card
        self.drop_card = DropFrame("dropZone")
        self.drop_card.paths_dropped.connect(self._add_paths)
        dc_l = QVBoxLayout(self.drop_card)
        dc_l.setContentsMargins(14, 12, 14, 12)
        dc_l.setSpacing(8)

        self.queue_stack = QStackedWidget()
        dc_l.addWidget(self.queue_stack, 1)

        # Empty Drop View
        empty_w = QWidget()
        em_l = QVBoxLayout(empty_w)
        em_l.setAlignment(Qt.AlignmentFlag.AlignCenter)
        em_l.setSpacing(8)
        em_icon = QLabel()
        em_icon.setAlignment(Qt.AlignmentFlag.AlignCenter)
        if self.icon_path:
            em_icon.setPixmap(QPixmap(str(self.icon_path)).scaled(52, 52, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation))
        self.lbl_drop_title = QLabel()
        self.lbl_drop_title.setObjectName("dropTitle")
        self.lbl_drop_title.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.lbl_drop_sub = QLabel()
        self.lbl_drop_sub.setObjectName("dropSub")
        self.lbl_drop_sub.setAlignment(Qt.AlignmentFlag.AlignCenter)
        em_btns = QHBoxLayout()
        em_btns.setSpacing(10)
        em_btns.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.btn_em_files = QPushButton()
        self.btn_em_dir = QPushButton()
        self.btn_em_files.clicked.connect(self._pick_files)
        self.btn_em_dir.clicked.connect(self._pick_folder)
        em_btns.addWidget(self.btn_em_files)
        em_btns.addWidget(self.btn_em_dir)
        em_l.addStretch()
        em_l.addWidget(em_icon)
        em_l.addWidget(self.lbl_drop_title)
        em_l.addWidget(self.lbl_drop_sub)
        em_l.addSpacing(4)
        em_l.addLayout(em_btns)
        em_l.addStretch()
        self.queue_stack.addWidget(empty_w)

        # Active Queue View
        q_w = QWidget()
        q_l = QVBoxLayout(q_w)
        q_l.setContentsMargins(0, 0, 0, 0)
        q_l.setSpacing(8)

        q_bar = QHBoxLayout()
        q_bar.setSpacing(8)
        self.btn_q_files = QPushButton()
        self.btn_q_dir = QPushButton()
        self.btn_q_clear = QPushButton()
        self.btn_q_clear.setObjectName("ghostBtn")
        self.btn_q_files.clicked.connect(self._pick_files)
        self.btn_q_dir.clicked.connect(self._pick_folder)
        self.btn_q_clear.clicked.connect(self._clear_queue)
        q_bar.addWidget(self.btn_q_files)
        q_bar.addWidget(self.btn_q_dir)
        q_bar.addWidget(self.btn_q_clear)
        q_bar.addStretch()

        self.lbl_out_path = QLabel()
        self.lbl_out_path.setObjectName("muted")
        self.btn_out_pick = QPushButton()
        self.btn_out_pick.setObjectName("ghostBtn")
        self.btn_out_pick.clicked.connect(self._pick_out_dir)
        self.chk_inplace = QCheckBox()
        self.chk_inplace.toggled.connect(self._on_inplace_toggled)
        q_bar.addWidget(self.lbl_out_path)
        q_bar.addWidget(self.btn_out_pick)
        q_bar.addWidget(self.chk_inplace)
        q_l.addLayout(q_bar)

        self.table = QTableWidget(0, 6)
        self.table.verticalHeader().setVisible(False)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        self.table.setSelectionBehavior(QTableWidget.SelectionBehavior.SelectRows)
        self.table.setShowGrid(False)
        hh = self.table.horizontalHeader()
        hh.setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        for c in (1, 2, 3, 4, 5):
            hh.setSectionResizeMode(c, QHeaderView.ResizeMode.ResizeToContents)
        q_l.addWidget(self.table, 1)
        self.queue_stack.addWidget(q_w)

        el.addWidget(self.drop_card, 1)

        # ---- Core 1-Row Control Strip ----
        ctrl_card = QFrame()
        ctrl_card.setObjectName("card")
        cc_l = QVBoxLayout(ctrl_card)
        cc_l.setContentsMargins(14, 11, 14, 11)
        cc_l.setSpacing(10)

        row1 = QHBoxLayout()
        row1.setSpacing(6)
        self.preset_grp = QButtonGroup(self)
        self.preset_btns: list[QPushButton] = []
        for idx in range(5):
            b = QPushButton()
            b.setObjectName("pillBtn")
            b.setCheckable(True)
            if idx == 1:
                b.setChecked(True)  # Default: Balanced 55 dB
            self.preset_grp.addButton(b, idx)
            self.preset_btns.append(b)
            row1.addWidget(b)
        self.preset_grp.idClicked.connect(self._on_preset_changed)

        self.spin_snr = QDoubleSpinBox()
        self.spin_snr.setRange(25.0, 96.0)
        self.spin_snr.setSingleStep(1.0)
        self.spin_snr.setValue(55.0)
        self.spin_snr.setSuffix(" dB")
        self.spin_snr.setFixedWidth(92)
        self.spin_snr.setVisible(False)
        self.spin_snr.valueChanged.connect(self._update_cmd_preview)
        row1.addWidget(self.spin_snr)

        self.spin_br = QDoubleSpinBox()
        self.spin_br.setRange(96.0, 3200.0)
        self.spin_br.setSingleStep(20.0)
        self.spin_br.setValue(440.0)
        self.spin_br.setDecimals(0)
        self.spin_br.setSuffix(" kbps")
        self.spin_br.setFixedWidth(104)
        self.spin_br.setVisible(False)
        self.spin_br.valueChanged.connect(self._update_cmd_preview)
        row1.addWidget(self.spin_br)

        row1.addStretch()

        self.btn_compat = QPushButton()
        self.btn_compat.setObjectName("pillBtn")
        self.btn_compat.setCheckable(True)
        self.btn_compat.toggled.connect(self._update_cmd_preview)
        row1.addWidget(self.btn_compat)

        self.btn_verify = QPushButton()
        self.btn_verify.setObjectName("pillBtn")
        self.btn_verify.setCheckable(True)
        self.btn_verify.setChecked(True)
        self.btn_verify.toggled.connect(self._update_cmd_preview)
        row1.addWidget(self.btn_verify)

        cc_l.addLayout(row1)

        # Row 2: Clean Hardware & Compute API Selector (Auto | CPU | GPU + Vulkan / OpenCL + detected GPU device)
        row2 = QHBoxLayout()
        row2.setSpacing(6)
        self.lbl_be = QLabel()
        self.lbl_be.setObjectName("muted")
        row2.addWidget(self.lbl_be)

        self.hw_grp = QButtonGroup(self)
        self.btn_hw_auto = QPushButton(); self.btn_hw_auto.setObjectName("pillBtn"); self.btn_hw_auto.setCheckable(True); self.btn_hw_auto.setChecked(True)
        self.btn_hw_cpu  = QPushButton(); self.btn_hw_cpu.setObjectName("pillBtn");  self.btn_hw_cpu.setCheckable(True)
        self.btn_hw_gpu  = QPushButton(); self.btn_hw_gpu.setObjectName("pillBtn");  self.btn_hw_gpu.setCheckable(True)
        for idx, b in enumerate((self.btn_hw_auto, self.btn_hw_cpu, self.btn_hw_gpu)):
            self.hw_grp.addButton(b, idx)
            row2.addWidget(b)
        self.hw_grp.idClicked.connect(self._on_hw_changed)

        self.lbl_gpu_api = QLabel()
        self.lbl_gpu_api.setObjectName("muted")
        self.api_grp = QButtonGroup(self)
        self.btn_api_vk = QPushButton("Vulkan"); self.btn_api_vk.setObjectName("pillBtn"); self.btn_api_vk.setCheckable(True); self.btn_api_vk.setChecked(True)
        self.btn_api_cl = QPushButton("OpenCL"); self.btn_api_cl.setObjectName("pillBtn"); self.btn_api_cl.setCheckable(True)
        self.api_grp.addButton(self.btn_api_vk, 0)
        self.api_grp.addButton(self.btn_api_cl, 1)
        self.api_grp.idClicked.connect(self._on_api_changed)

        self.cmb_gpu_dev = QComboBox()
        self.cmb_gpu_dev.setMinimumWidth(220)
        self.cmb_gpu_dev.currentIndexChanged.connect(self._on_gpu_dev_changed)

        for w in (self.lbl_gpu_api, self.btn_api_vk, self.btn_api_cl, self.cmb_gpu_dev):
            w.setVisible(False)
            row2.addWidget(w)

        row2.addStretch()
        self.lbl_hw_summary = QLabel()
        self.lbl_hw_summary.setObjectName("muted")
        row2.addWidget(self.lbl_hw_summary)
        cc_l.addLayout(row2)
        el.addWidget(ctrl_card)

        # ---- Collapsible Advanced Drawer ----
        self.drawer = QFrame()
        self.drawer.setObjectName("drawer")
        self.drawer.setVisible(False)
        dr_l = QVBoxLayout(self.drawer)
        dr_l.setContentsMargins(14, 11, 14, 11)
        dr_l.setSpacing(8)

        g_adv = QHBoxLayout()
        g_adv.setSpacing(12)
        self.chk_max_br = QCheckBox()
        self.chk_max_br.toggled.connect(self._on_max_br_toggled)
        self.spin_max_br = QDoubleSpinBox()
        self.spin_max_br.setRange(128.0, 3200.0)
        self.spin_max_br.setValue(520.0)
        self.spin_max_br.setDecimals(0)
        self.spin_max_br.setEnabled(False)
        self.spin_max_br.setFixedWidth(80)
        self.spin_max_br.valueChanged.connect(self._update_cmd_preview)

        self.lbl_jobs = QLabel()
        self.lbl_jobs.setObjectName("muted")
        self.spin_jobs = QSpinBox()
        self.spin_jobs.setRange(1, 16)
        self.spin_jobs.setValue(1)
        self.spin_jobs.setFixedWidth(56)
        self.spin_jobs.valueChanged.connect(self._update_cmd_preview)

        self.lbl_workers = QLabel()
        self.lbl_workers.setObjectName("muted")
        self.spin_workers = QSpinBox()
        self.spin_workers.setRange(1, 32)
        self.spin_workers.setValue(min(os.cpu_count() or 8, 8))
        self.spin_workers.setFixedWidth(56)
        self.spin_workers.valueChanged.connect(self._update_cmd_preview)

        self.lbl_dev = QLabel()
        self.lbl_dev.setObjectName("muted")
        self.spin_dev = QSpinBox()
        self.spin_dev.setRange(0, 8)
        self.spin_dev.setValue(0)
        self.spin_dev.setFixedWidth(52)
        self.spin_dev.valueChanged.connect(self._update_cmd_preview)

        for w in (self.chk_max_br, self.spin_max_br, self.lbl_jobs, self.spin_jobs,
                  self.lbl_workers, self.spin_workers, self.lbl_dev, self.spin_dev):
            g_adv.addWidget(w)
        g_adv.addStretch()
        dr_l.addLayout(g_adv)

        flags_row = QHBoxLayout()
        flags_row.setSpacing(14)
        self.chk_rec = QCheckBox(); self.chk_rec.setChecked(True)
        self.chk_smaller = QCheckBox(); self.chk_smaller.setChecked(True)
        self.chk_skip = QCheckBox()
        self.chk_force = QCheckBox()
        self.chk_dry = QCheckBox()
        self.chk_nometa = QCheckBox()
        self.chk_notag = QCheckBox()
        for c in (self.chk_rec, self.chk_smaller, self.chk_skip, self.chk_force,
                  self.chk_dry, self.chk_nometa, self.chk_notag):
            c.toggled.connect(self._update_cmd_preview)
            flags_row.addWidget(c)
        flags_row.addStretch()
        dr_l.addLayout(flags_row)

        cmd_row = QHBoxLayout()
        cmd_row.setSpacing(8)
        self.txt_cmd = QLineEdit()
        self.txt_cmd.setReadOnly(True)
        self.txt_cmd.setFont(QFont("Consolas", 10))
        self.btn_copy = QPushButton()
        self.btn_copy.setObjectName("ghostBtn")
        self.btn_copy.clicked.connect(self._copy_cmd)
        cmd_row.addWidget(self.txt_cmd, 1)
        cmd_row.addWidget(self.btn_copy)
        dr_l.addLayout(cmd_row)

        el.addWidget(self.drawer)

        # ---- Bottom Action Dock ----
        self.prog = QProgressBar()
        self.prog.setTextVisible(False)
        self.prog.setValue(0)
        el.addWidget(self.prog)

        dock = QHBoxLayout()
        dock.setSpacing(10)
        self.lbl_status = QLabel()
        self.lbl_status.setObjectName("muted")
        dock.addWidget(self.lbl_status, 1)

        self.btn_open_out = QPushButton()
        self.btn_open_out.setObjectName("ghostBtn")
        self.btn_open_out.setEnabled(False)
        self.btn_open_out.clicked.connect(self._open_output_dir)
        dock.addWidget(self.btn_open_out)

        self.btn_start = QPushButton()
        self.btn_start.setObjectName("primaryBtn")
        self.btn_start.clicked.connect(self._on_start_stop)
        dock.addWidget(self.btn_start)
        el.addLayout(dock)

        self.stack.addWidget(p_enc)

        # === PAGE 1: ANALYZE (--analyze AVX2 Comparator) ===
        p_an = QWidget()
        al = QVBoxLayout(p_an)
        al.setContentsMargins(0, 0, 0, 0)
        al.setSpacing(12)

        an_card = QFrame()
        an_card.setObjectName("card")
        acl = QVBoxLayout(an_card)
        acl.setContentsMargins(18, 16, 18, 16)
        acl.setSpacing(10)

        self.lbl_an_title = QLabel()
        self.lbl_an_title.setObjectName("dropTitle")
        self.lbl_an_sub = QLabel()
        self.lbl_an_sub.setObjectName("dropSub")
        acl.addWidget(self.lbl_an_title)
        acl.addWidget(self.lbl_an_sub)

        fg = QGridLayout()
        fg.setSpacing(8)
        self.lbl_an_enc = QLabel()
        self.txt_an_enc = DropLineEdit()
        self.btn_an_enc = QPushButton()
        self.btn_an_enc.clicked.connect(lambda: self._pick_an_file(self.txt_an_enc))

        self.lbl_an_ref = QLabel()
        self.txt_an_ref = DropLineEdit()
        self.btn_an_ref = QPushButton()
        self.btn_an_ref.clicked.connect(lambda: self._pick_an_file(self.txt_an_ref))

        fg.addWidget(self.lbl_an_enc, 0, 0)
        fg.addWidget(self.txt_an_enc, 0, 1)
        fg.addWidget(self.btn_an_enc, 0, 2)
        fg.addWidget(self.lbl_an_ref, 1, 0)
        fg.addWidget(self.txt_an_ref, 1, 1)
        fg.addWidget(self.btn_an_ref, 1, 2)
        acl.addLayout(fg)

        an_act = QHBoxLayout()
        self.lbl_an_err = QLabel()
        self.lbl_an_err.setObjectName("muted")
        self.btn_an_run = QPushButton()
        self.btn_an_run.setObjectName("primaryBtn")
        self.btn_an_run.clicked.connect(self._run_analyze)
        an_act.addWidget(self.lbl_an_err, 1)
        an_act.addWidget(self.btn_an_run)
        acl.addLayout(an_act)
        al.addWidget(an_card)

        # 6 KPI Metric Cards
        kpi_grid = QGridLayout()
        kpi_grid.setSpacing(10)
        self.kpi_cards: list[tuple[QLabel, QLabel, QLabel]] = []
        for idx in range(6):
            kf = QFrame()
            kf.setObjectName("kpiCard")
            kl = QVBoxLayout(kf)
            kl.setContentsMargins(16, 14, 16, 14)
            kl.setSpacing(4)
            lt = QLabel(); lt.setObjectName("kpiLabel")
            lv = QLabel("—"); lv.setObjectName("kpiValue")
            ls = QLabel(" "); ls.setObjectName("kpiSub")
            kl.addWidget(lt); kl.addWidget(lv); kl.addWidget(ls)
            self.kpi_cards.append((lt, lv, ls))
            kpi_grid.addWidget(kf, idx // 3, idx % 3)
        al.addLayout(kpi_grid)
        al.addStretch()
        self.stack.addWidget(p_an)

    # =========================================================================
    # Localization & UI State Sync
    # =========================================================================
    def _apply_i18n(self):
        t = self.tr_s
        self.btn_tab_enc.setText(t("tab_encode"))
        self.btn_tab_an.setText(t("tab_analyze"))
        self.btn_adv.setText(t("advanced"))
        self.btn_lang.setText("EN" if self.lang == "zh" else "中文")

        self.lbl_drop_title.setText(t("drop_title"))
        self.lbl_drop_sub.setText(t("drop_sub"))
        self.btn_em_files.setText(t("add_files"))
        self.btn_em_dir.setText(t("add_folder"))
        self.btn_q_files.setText(t("add_files"))
        self.btn_q_dir.setText(t("add_folder"))
        self.btn_q_clear.setText(t("clear"))
        self.btn_out_pick.setText(t("choose_out"))
        self.chk_inplace.setText("原地覆盖" if self.lang == "zh" else "In-place")
        self._refresh_out_label()

        self.table.setHorizontalHeaderLabels([
            t("col_file"), t("col_size"), t("col_br"), t("col_snr"), t("col_speed"), t("col_status")
        ])

        pkeys = ["preset_compact", "preset_balanced", "preset_quality", "preset_snr", "preset_bitrate"]
        for b, k in zip(self.preset_btns, pkeys):
            b.setText(t(k))

        self.lbl_be.setText(t("backend"))
        self.btn_hw_auto.setText(t("be_auto"))
        self.btn_hw_cpu.setText(t("be_cpu"))
        self.btn_hw_gpu.setText(t("be_gpu"))
        self.lbl_gpu_api.setText(t("gpu_api"))
        self._refresh_gpu_combo()

        self.btn_compat.setText(t("compat"))
        self.btn_compat.setToolTip(t("compat_tip"))
        self.btn_verify.setText(t("verify"))
        self.btn_verify.setToolTip(t("verify_tip"))

        self.chk_max_br.setText(t("max_br"))
        self.lbl_jobs.setText(t("jobs"))
        self.lbl_workers.setText(t("workers"))
        self.lbl_dev.setText(t("device"))
        self.chk_rec.setText(t("recursive"))
        self.chk_smaller.setText(t("keep_smaller"))
        self.chk_skip.setText(t("skip_existing"))
        self.chk_force.setText(t("force"))
        self.chk_dry.setText(t("dry_run"))
        self.chk_nometa.setText(t("no_meta"))
        self.chk_notag.setText(t("no_tag"))
        self.btn_copy.setText(t("copy_cmd"))

        self.btn_open_out.setText(t("open_out"))
        if not self.worker or not self.worker.isRunning():
            self.btn_start.setText(t("start"))
            if not self.queue_items:
                self.lbl_status.setText(t("ready") if self.cli_bin else t("no_cli"))
        else:
            self.btn_start.setText(t("stop"))

        self.lbl_an_title.setText(t("an_title"))
        self.lbl_an_sub.setText(t("an_sub"))
        self.lbl_an_enc.setText(t("an_enc"))
        self.lbl_an_ref.setText(t("an_ref"))
        self.btn_an_enc.setText(t("an_pick"))
        self.btn_an_ref.setText(t("an_pick"))
        self.btn_an_run.setText(t("an_run"))
        kkeys = ["kpi_snr", "kpi_p01", "kpi_seg", "kpi_save", "kpi_safe", "kpi_speed"]
        for (lt, _, _), k in zip(self.kpi_cards, kkeys):
            lt.setText(t(k))

    def _toggle_lang(self):
        self.lang = "en" if self.lang == "zh" else "zh"
        self._apply_i18n()

    def _switch_page(self, idx: int):
        self.stack.setCurrentIndex(idx)
        self.btn_adv.setVisible(idx == 0)

    def _toggle_advanced(self, on: bool):
        self.drawer.setVisible(on)

    def _on_preset_changed(self, idx: int):
        self.spin_snr.setVisible(idx == 3)
        self.spin_br.setVisible(idx == 4)
        self.chk_max_br.setEnabled(idx != 4)
        if idx == 4:
            self.chk_max_br.setChecked(False)
        self._update_cmd_preview()

    def _on_hw_changed(self, idx: int):
        is_gpu = (idx == 2)
        for w in (self.lbl_gpu_api, self.btn_api_vk, self.btn_api_cl, self.cmb_gpu_dev):
            w.setVisible(is_gpu)
        self._refresh_gpu_combo()
        self._update_cmd_preview()

    def _on_api_changed(self, idx: int):
        self._refresh_gpu_combo()
        self._update_cmd_preview()

    def _on_gpu_dev_changed(self, idx: int):
        if idx >= 0:
            self.spin_dev.blockSignals(True)
            self.spin_dev.setValue(idx)
            self.spin_dev.blockSignals(False)
        self._update_cmd_preview()

    def _refresh_gpu_combo(self):
        api_key = "vulkan" if self.api_grp.checkedId() == 0 else "opencl"
        devs = self.hw_devices.get(api_key, [])
        cur = max(0, self.spin_dev.value())
        self.cmb_gpu_dev.blockSignals(True)
        self.cmb_gpu_dev.clear()
        if devs:
            for i, name in enumerate(devs):
                self.cmb_gpu_dev.addItem(f"GPU {i}: {name}")
            self.cmb_gpu_dev.setCurrentIndex(min(cur, len(devs) - 1))
        else:
            self.cmb_gpu_dev.addItem(self.tr_s("gpu_none"))
        self.cmb_gpu_dev.blockSignals(False)

        vk_list = self.hw_devices.get("vulkan", [])
        cl_list = self.hw_devices.get("opencl", [])
        if self.hw_grp.checkedId() == 0:
            if vk_list:
                self.lbl_hw_summary.setText(f"Auto → Vulkan ({vk_list[0]})")
            elif cl_list:
                self.lbl_hw_summary.setText(f"Auto → OpenCL ({cl_list[0]})")
            else:
                self.lbl_hw_summary.setText("Auto → CPU (AVX2+FMA3)")
        elif self.hw_grp.checkedId() == 1:
            self.lbl_hw_summary.setText(f"CPU ({os.cpu_count() or 8} threads · AVX2+FMA3)")
        else:
            self.lbl_hw_summary.setText("")

    def _on_max_br_toggled(self, on: bool):
        self.spin_max_br.setEnabled(on)
        self._update_cmd_preview()

    def _on_inplace_toggled(self, on: bool):
        self.in_place = on
        self.btn_out_pick.setEnabled(not on)
        self._refresh_out_label()
        self._update_cmd_preview()

    def _refresh_out_label(self):
        if self.in_place:
            self.lbl_out_path.setText(self.tr_s("out_inplace"))
        elif self.custom_out_dir:
            s = str(self.custom_out_dir)
            if len(s) > 34:
                s = "…" + s[-32:]
            self.lbl_out_path.setText(self.tr_s("out_custom") + s)
        else:
            self.lbl_out_path.setText(self.tr_s("out_auto"))

    # =========================================================================
    # Queue Management
    # =========================================================================
    def _pick_files(self):
        files, _ = QFileDialog.getOpenFileNames(
            self, self.tr_s("add_files"), "", "Audio (*.flac *.wav *.aiff *.aif);;All (*)"
        )
        if files:
            self._add_paths([Path(f) for f in files])

    def _pick_folder(self):
        d = QFileDialog.getExistingDirectory(self, self.tr_s("add_folder"))
        if d:
            self._add_paths([Path(d)])

    def _pick_out_dir(self):
        d = QFileDialog.getExistingDirectory(self, self.tr_s("choose_out"))
        if d:
            self.custom_out_dir = Path(d)
            self._refresh_out_label()
            self._update_cmd_preview()

    def _add_paths(self, paths: list[Path]):
        existing = set(self.queue_items)
        added = 0
        for p in paths:
            if not p.exists():
                continue
            if p.is_file() and p.suffix.lower() not in AUDIO_EXTS:
                continue
            if p in existing:
                continue
            self.queue_items.append(p)
            existing.add(p)
            row = self.table.rowCount()
            self.table.insertRow(row)
            label = f"📁 {p.name}" if p.is_dir() else p.name
            it0 = QTableWidgetItem(label)
            it0.setToolTip(str(p))
            sz = "DIR" if p.is_dir() else fmt_bytes(p.stat().st_size)
            self.table.setItem(row, 0, it0)
            self.table.setItem(row, 1, QTableWidgetItem(sz))
            self.table.setItem(row, 2, QTableWidgetItem("—"))
            self.table.setItem(row, 3, QTableWidgetItem("—"))
            self.table.setItem(row, 4, QTableWidgetItem("—"))
            st_it = QTableWidgetItem(self.tr_s("st_wait"))
            st_it.setForeground(QColor("#8B96A8"))
            self.table.setItem(row, 5, st_it)
            added += 1
        if self.queue_items:
            self.queue_stack.setCurrentIndex(1)
            self.drop_card.setObjectName("card")
            self.drop_card.style().polish(self.drop_card)
        if added:
            self._update_cmd_preview()

    def _clear_queue(self):
        if self.worker and self.worker.isRunning():
            return
        self.queue_items.clear()
        self.table.setRowCount(0)
        self.prog.setValue(0)
        self.queue_stack.setCurrentIndex(0)
        self.drop_card.setObjectName("dropZone")
        self.drop_card.style().polish(self.drop_card)
        self.lbl_status.setText(self.tr_s("ready"))
        self._update_cmd_preview()

    # =========================================================================
    # CLI Command Construction
    # =========================================================================
    def _mode_flags(self) -> list[str]:
        pid = self.preset_grp.checkedId()
        if pid == 0:
            flags = ["--auto", "compact"]
        elif pid == 1:
            flags = ["--auto", "balanced"]
        elif pid == 2:
            flags = ["--auto", "quality"]
        elif pid == 3:
            flags = ["--snr", f"{self.spin_snr.value():.2f}"]
        else:
            flags = ["--bitrate", f"{self.spin_br.value():.0f}"]

        if pid != 4 and self.chk_max_br.isChecked():
            flags += ["--max-bitrate", f"{self.spin_max_br.value():.0f}"]

        hw_id = self.hw_grp.checkedId()
        if hw_id == 1:
            be = "cpu"
        elif hw_id == 2:
            be = "vulkan" if self.api_grp.checkedId() == 0 else "opencl"
        else:
            be = "auto"
        if be != "auto":
            flags += ["--backend", be]
        if self.spin_dev.value() > 0:
            flags += ["--device", str(self.spin_dev.value())]
        if self.spin_workers.value() != min(os.cpu_count() or 8, 8):
            flags += ["-w", str(self.spin_workers.value())]
        if self.btn_compat.isChecked():
            flags.append("--compat")
        if self.btn_verify.isChecked():
            flags.append("--verify")
        if self.chk_smaller.isChecked():
            flags.append("--keep-smaller")
        if self.chk_skip.isChecked():
            flags.append("--skip-existing")
        if self.chk_force.isChecked():
            flags.append("--force")
        if self.chk_dry.isChecked():
            flags.append("--dry-run")
        if self.chk_nometa.isChecked():
            flags.append("--no-metadata")
        if self.chk_notag.isChecked():
            flags.append("--no-encoder-tag")
        return flags

    def _resolve_dst(self, src: Path) -> Path:
        if self.in_place:
            return src
        out_root = self.custom_out_dir if self.custom_out_dir else (src.parent / "flatflac_out")
        if src.is_dir():
            return out_root / src.name if self.custom_out_dir else (src.parent / f"{src.name}_flatflac")
        return out_root / f"{src.stem}.flac"

    def _build_cmd_for(self, src: Path, dst: Path) -> list[str]:
        exe = str(self.cli_bin) if self.cli_bin else "flatflac"
        cmd = [exe, str(src)]
        if self.in_place:
            cmd.append("--in-place")
        else:
            cmd += ["-o", str(dst)]
        if src.is_dir():
            if self.chk_rec.isChecked():
                cmd.append("-r")
            if self.spin_jobs.value() > 1:
                cmd += ["-j", str(self.spin_jobs.value())]
        cmd += self._mode_flags()
        cmd.append("--json")
        return cmd

    def _update_cmd_preview(self):
        if self.queue_items:
            src = self.queue_items[0]
            cmd = self._build_cmd_for(src, self._resolve_dst(src))
        else:
            exe = "flatflac"
            cmd = [exe, "<input.flac>", "-o", "<output.flac>"] + self._mode_flags()
        self.txt_cmd.setText(" ".join(f'"{a}"' if " " in a else a for a in cmd))

    def _copy_cmd(self):
        QApplication.clipboard().setText(self.txt_cmd.text())
        self.btn_copy.setText(self.tr_s("copied"))
        QTimer.singleShot(1200, lambda: self.btn_copy.setText(self.tr_s("copy_cmd")))

    # =========================================================================
    # Encoding Execution
    # =========================================================================
    def _on_start_stop(self):
        if self.worker and self.worker.isRunning():
            self.worker.stop()
            return
        if not self.cli_bin:
            self.lbl_status.setText(self.tr_s("no_cli"))
            return
        if not self.queue_items:
            self._pick_files()
            return

        tasks: list[QueueTask] = []
        for row, src in enumerate(self.queue_items):
            dst = self._resolve_dst(src)
            if not self.in_place and not self.chk_dry.isChecked():
                (dst if src.is_dir() else dst.parent).mkdir(parents=True, exist_ok=True)
            tasks.append(QueueTask(row=row, src=src, dst=dst, is_dir=src.is_dir(), cmd=self._build_cmd_for(src, dst)))
            self.table.setItem(row, 5, QTableWidgetItem(self.tr_s("st_wait")))

        self.last_out_dir = tasks[0].dst if tasks[0].is_dir else tasks[0].dst.parent
        self.run_stats = {"ok": 0, "done": 0, "tot": len(tasks), "orig_b": 0, "out_b": 0, "rts": []}
        self.prog.setMaximum(len(tasks))
        self.prog.setValue(0)
        self.btn_start.setObjectName("stopBtn")
        self.btn_start.style().polish(self.btn_start)
        self.btn_start.setText(self.tr_s("stop"))
        self.lbl_status.setText(self.tr_s("running").format(done=0, tot=len(tasks)))

        self.worker = EncodeWorker(tasks)
        self.worker.row_started.connect(self._on_row_started)
        self.worker.row_done.connect(self._on_row_done)
        self.worker.all_finished.connect(self._on_all_finished)
        self.worker.start()

    def _on_row_started(self, row: int):
        it = QTableWidgetItem(self.tr_s("st_run"))
        it.setForeground(QColor("#22D3EE"))
        self.table.setItem(row, 5, it)

    def _on_row_done(self, row: int, res: dict):
        self.run_stats["done"] += 1
        self.prog.setValue(self.run_stats["done"])
        st = res.get("status", "error")

        if st == "ok":
            self.run_stats["ok"] += 1
            ob = int(res.get("orig_bytes", 0))
            nb = int(res.get("out_bytes", 0))
            self.run_stats["orig_b"] += ob
            self.run_stats["out_b"] += nb
            rt = float(res.get("total_rt", 0.0))
            if rt > 0:
                self.run_stats["rts"].append(rt)

            if "batch_tot" in res:
                self.table.setItem(row, 2, QTableWidgetItem(f"{res['batch_ok']}/{res['batch_tot']}"))
                self.table.setItem(row, 3, QTableWidgetItem("—"))
            else:
                kbps = res.get("out_kbps", 0.0)
                sav = res.get("savings_pct", 0.0)
                self.table.setItem(row, 2, QTableWidgetItem(f"{kbps:.1f}k (-{sav:.1f}%)"))
                snr = res.get("snr_db")
                self.table.setItem(row, 3, QTableWidgetItem(f"{snr:.2f} dB" if snr else "—"))
            self.table.setItem(row, 4, QTableWidgetItem(f"{rt:.1f}×" if rt > 0 else "—"))
            tag = self.tr_s("st_ok")
            if res.get("verified"):
                tag += " ✓"
            if res.get("capped_max_bitrate"):
                tag += " [cap]"
            it = QTableWidgetItem(tag)
            it.setForeground(QColor("#22C55E"))
            self.table.setItem(row, 5, it)
        elif st in ("skipped", "dry_run"):
            self.run_stats["ok"] += 1
            it = QTableWidgetItem(self.tr_s("st_skip" if st == "skipped" else "st_dry"))
            it.setForeground(QColor("#F59E0B"))
            self.table.setItem(row, 5, it)
        else:
            it = QTableWidgetItem(self.tr_s("st_err"))
            it.setForeground(QColor("#F43F5E"))
            it.setToolTip(res.get("error", ""))
            self.table.setItem(row, 5, it)

        self.lbl_status.setText(self.tr_s("running").format(done=self.run_stats["done"], tot=self.run_stats["tot"]))

    def _on_all_finished(self, ok_cnt: int, fail_cnt: int):
        self.btn_start.setObjectName("primaryBtn")
        self.btn_start.style().polish(self.btn_start)
        self.btn_start.setText(self.tr_s("start"))
        if self.last_out_dir and self.last_out_dir.exists():
            self.btn_open_out.setEnabled(True)

        ob = self.run_stats["orig_b"]
        nb = self.run_stats["out_b"]
        saved = max(0, ob - nb)
        pct = (100.0 * saved / ob) if ob > 0 else 0.0
        rts = self.run_stats["rts"]
        mean_rt = (sum(rts) / len(rts)) if rts else 0.0
        self.lbl_status.setText(
            self.tr_s("done_summary").format(ok=ok_cnt, tot=self.run_stats["tot"], saved=fmt_bytes(saved), pct=pct, rt=mean_rt)
        )

    def _open_output_dir(self):
        if not self.last_out_dir or not self.last_out_dir.exists():
            return
        if os.name == "nt":
            os.startfile(str(self.last_out_dir))
        elif platform.system() == "Darwin":
            subprocess.Popen(["open", str(self.last_out_dir)])
        else:
            subprocess.Popen(["xdg-open", str(self.last_out_dir)])

    # =========================================================================
    # Analyze (--analyze AVX2 Comparator)
    # =========================================================================
    def _pick_an_file(self, target: QLineEdit):
        f, _ = QFileDialog.getOpenFileName(self, self.tr_s("an_pick"), "", "Audio (*.flac *.wav *.aiff *.aif);;All (*)")
        if f:
            target.setText(f)

    def _run_analyze(self):
        if not self.cli_bin:
            self.lbl_an_err.setText(self.tr_s("no_cli"))
            return
        enc = self.txt_an_enc.text().strip()
        ref = self.txt_an_ref.text().strip()
        if not enc or not ref:
            return
        self.btn_an_run.setEnabled(False)
        self.lbl_an_err.setText(self.tr_s("an_running"))
        cmd = [str(self.cli_bin), enc, "--analyze", ref, "--json"]
        self.an_worker = AnalyzeWorker(cmd)
        self.an_worker.finished_json.connect(self._on_analyze_done)
        self.an_worker.start()

    def _on_analyze_done(self, res: dict):
        self.btn_an_run.setEnabled(True)
        if res.get("status") != "ok":
            self.lbl_an_err.setText(res.get("error", "Analyze failed"))
            return
        self.lbl_an_err.setText(f"{res.get('channels')}ch · {res.get('bits')}-bit / {res.get('sample_rate')} Hz · {res.get('duration_s', 0):.1f}s")
        self._set_kpi(0, f"{res['snr_db']:.2f} dB", f"D = {res['weighted_d']:.3e}")
        self._set_kpi(1, f"{res['p01_db']:.2f} dB", f"P10 {res['p10_db']:.2f} · Worst {res['worst512_db']:.1f} dB")
        self._set_kpi(2, f"{res['seg_snr_db']:.2f} dB", "Exact" if res.get("exact") else "512-sample active")
        self._set_kpi(3, f"-{res['savings_pct']:.1f}%", f"{res['input_kbps']:.1f}k vs {res['ref_kbps']:.1f}k")
        clips, tv = res.get("new_clips", 0), res.get("t_viol_samples", 0)
        safe_ok = (clips == 0 and tv == 0 and res.get("md5_ok", False))
        self._set_kpi(4, "PASS ✓" if safe_ok else "FAIL", f"Clips {clips} · T_ijh {tv} · MD5 ✓",
                      color="#22C55E" if safe_ok else "#F43F5E")
        self._set_kpi(5, f"{res['audit_ms']:.1f} ms", f"{res['audit_rt']:.0f}× RT (total {res['total_ms']:.0f} ms)")

    def _set_kpi(self, idx: int, val: str, sub: str, color: str = "#FFFFFF"):
        _, lv, ls = self.kpi_cards[idx]
        lv.setText(val)
        lv.setStyleSheet(f"color: {color};")
        ls.setText(sub)


def main():
    if os.name == "nt":
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID(f"FlatFLAC.Desktop.{VERSION}")
        except Exception:
            pass

    app = QApplication(sys.argv)
    app.setStyleSheet(QSS)
    win = FlatFlacWindow()
    win.show()

    # Optional automated screenshot mode for CI/visual QA: --screenshot <enc.png> <an.png>
    if "--screenshot" in sys.argv:
        idx = sys.argv.index("--screenshot")
        out_enc = sys.argv[idx + 1] if idx + 1 < len(sys.argv) else "gui_130_encode.png"
        out_an = sys.argv[idx + 2] if idx + 2 < len(sys.argv) else "gui_130_analyze.png"

        def snap():
            # Populate realistic demo data if empty so visual layout can be inspected
            win.grab().save(out_enc)
            win._switch_page(1)
            win.btn_tab_an.setChecked(True)
            win._set_kpi(0, "55.00 dB", "D = 3.458e-02")
            win._set_kpi(1, "46.50 dB", "P10 51.42 · Worst 42.1 dB")
            win._set_kpi(2, "54.18 dB", "512-sample active")
            win._set_kpi(3, "-68.4%", "460.6k vs 1458.2k")
            win._set_kpi(4, "PASS ✓", "Clips 0 · T_ijh 0 · MD5 ✓", color="#22C55E")
            win._set_kpi(5, "9.2 ms", "21977× RT (total 402 ms)")
            QTimer.singleShot(150, lambda: (win.grab().save(out_an), app.quit()))

        QTimer.singleShot(350, snap)

    sys.exit(app.exec())


if __name__ == "__main__":
    main()
