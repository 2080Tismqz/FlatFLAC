#!/usr/bin/env python3
"""FlatFLAC 1.4.0 — Minimalist Cross-Platform Desktop GUI (Windows / Linux / macOS)
Drives the native C11 `flatflac` binary (CPU AVX2+FMA3 / Vulkan 1.1 / OpenCL 1.2 + --compat + --analyze).
Design language: Deep Obsidian (#0B0E14) + Electric Cyan (#19D3EE), aligned with the FlatFLAC 1.4.0 icon.
"""
from __future__ import annotations

import json
import os
import platform
import shlex
import shutil
import subprocess
import sys
import threading
import math
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from PyQt6.QtCore import QUrl, QSize, Qt, QThread, QTimer, pyqtSignal
from PyQt6.QtGui import QDesktopServices, QPainter, QPen, QAction, QColor, QDragEnterEvent, QDropEvent, QFont, QIcon, QPixmap
from PyQt6.QtWidgets import (
    QApplication,
    QButtonGroup,
    QCheckBox as BaseCheckBox,
    QStyle,
    QStyleOptionButton,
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
    QMessageBox,
    QSizePolicy,
    QPushButton,
    QProgressBar,
    QSpinBox,
    QStackedWidget,
    QTableWidget,
    QTableWidgetItem,
    QVBoxLayout,
    QWidget,
)

VERSION = "1.4.0"
DEFAULT_FOLDER = "flatflac_output"
# Indicative SNR at q = 2 * 0.05 * RMS and noise power q^2 / 12.
# The actual lattice, local bounds and LSB floors are signal-dependent.
MIN_CUSTOM_SNR = round(10 * math.log10(12 / (2 * 0.05) ** 2), 2)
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
        "add_files": "+ 添加文件",
        "add_folder": "+ 添加文件夹",
        "clear": "清空",
        "reset": "恢复默认",
        "select_all": "全选",
        "remove": "移除勾选",
        "removed": "已从列表移除 {count} 项，未删除源文件",
        "conflict_title": "发现同名输出",
        "conflict": "有 {count} 个文件重名，将自动添加编号。继续编码吗？",
        "active": "正在编码 {active} 首 · 已处理 {done}/{tot}",
        "cancelled": "已停止 · 已处理 {done}/{tot}",
        "empty_folder": "未找到可导入的音频文件",
        "st_stop": "已停止",
        "out_auto": "输出：flatflac_output",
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
        "verify_tip": "进程内 libFLAC CRC/MD5 解码 + 多线程 AVX2 失真与削波审计（约 0.3s）",
        "max_br": "码率封顶 (kbps)",
        "jobs": "同时编码曲数",
        "workers": "总线程数",
        "recursive": "导入含子目录",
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
        "done_summary": "完成 {ok}/{tot}{comparison} · 均值 {rt:.1f}× RT",
        "col_file": "文件 / 文件夹",
        "col_size": "压缩前 → 压缩后",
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
        "add_files": "+ Add Files",
        "add_folder": "+ Add Folder",
        "clear": "Clear",
        "reset": "Reset",
        "select_all": "Select all",
        "remove": "Remove checked",
        "removed": "Removed {count} queue entries. Original files kept.",
        "conflict_title": "Output name conflict",
        "conflict": "Files with conflicting names ({count}) will be numbered. Continue?",
        "active": "Encoding {active} · Processed {done}/{tot}",
        "cancelled": "Stopped · Processed {done}/{tot}",
        "empty_folder": "No supported audio files to import",
        "st_stop": "Stopped",
        "out_auto": "Output: flatflac_output",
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
        "verify_tip": "In-process libFLAC CRC/MD5 decode + multithreaded AVX2 distortion & clip audit (~0.3s)",
        "max_br": "Max Bitrate (kbps)",
        "jobs": "Parallel tracks",
        "workers": "Total threads",
        "recursive": "Import subfolders",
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
        "done_summary": "Done {ok}/{tot}{comparison} · Mean {rt:.1f}× RT",
        "col_file": "File / Folder",
        "col_size": "Before → After",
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
# Obsidian + Electric Cyan QSS Theme (Matches FlatFLAC 1.4.0 Icon)
# =============================================================================
QSS = """
QMainWindow, QWidget#root, QMessageBox {
    background-color: #0B0E14;
    color: #F3F6FA;
    font-family: "Segoe UI Variable", "Segoe UI", "Microsoft YaHei UI", "PingFang SC", "Noto Sans CJK SC", sans-serif;
    font-size: 13px;
}
QLabel { color: #E8EDF5; background: transparent; }
QMessageBox QLabel { color: #F3F6FA; }
QMessageBox QLabel#qt_msgbox_informativelabel { color: #C9D8E9; }
QMessageBox QTextEdit {
    background: #111721; color: #E8EDF5; border: 1px solid #344256;
    selection-background-color: #145369; selection-color: white; padding: 6px;
}
QMessageBox QPushButton:default { background: #22D3EE; color: #07141B; font-weight: 600; }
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
    padding: 5px 7px;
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
QComboBox::drop-down { border: none; width: 24px; }
QComboBox::down-arrow { image: none; width: 0px; height: 0px; }
QComboBox { padding-right: 24px; min-height: 20px; }
QComboBox:disabled { color: #71859F; }
QComboBox QAbstractItemView {
    background-color: #131924;
    color: #F1F5F9;
    selection-background-color: rgba(25, 211, 238, 0.22);
    selection-color: #22D3EE;
    border: 1px solid #253042;
}

QSpinBox, QDoubleSpinBox { padding: 0; min-height: 26px; font-size: 13px; }
QFrame#stepper { background: #0F141C; border: 1px solid #2D3A50; border-radius: 7px; }
QFrame#stepper:disabled { border-color: #202936; }
QFrame#stepper QSpinBox, QFrame#stepper QDoubleSpinBox {
    background: #0F141C; border: 0; border-radius: 0; padding: 0;
}
QFrame#stepper QSpinBox:focus, QFrame#stepper QDoubleSpinBox:focus { background: #163344; color: #71E8FF; }
QFrame#stepper QSpinBox:disabled, QFrame#stepper QDoubleSpinBox:disabled { color: #687A94; }
QPushButton#less, QPushButton#more {
    padding: 0; border: none; border-radius: 0; background: #192334;
    color: #C7D6E9; font-size: 16px; font-weight: 500;
}
QPushButton#less { border-top-left-radius: 6px; border-bottom-left-radius: 6px; }
QPushButton#more { border-top-right-radius: 6px; border-bottom-right-radius: 6px; }
QPushButton#less:hover, QPushButton#more:hover { background: #1D3D50; color: #69EAFF; }
QPushButton#less:pressed, QPushButton#more:pressed { background: #124859; }
QPushButton#less:disabled, QPushButton#more:disabled { background: #131B27; color: #56647A; }
QCheckBox:disabled { color: #64758B; }
QCheckBox#overwrite:checked { color: #F8BB77; }
QCheckBox#overwrite::indicator:checked { background: #F8BB77; border-color: #F8BB77; }
QCheckBox { color: #C4CEDC; spacing: 6px; font-size: 12px; }
QCheckBox::indicator {
    width: 15px; height: 15px; border-radius: 4px;
    border: 1px solid #35445C; background-color: #0F141C;
}
QCheckBox::indicator:checked { background-color: #19D3EE; border-color: #19D3EE; }

QTableWidget::indicator { width: 14px; height: 14px; border-radius: 4px; border: 1px solid #52647C; background: #101722; }
QTableWidget::indicator:hover { border-color: #19D3EE; }
QTableWidget::indicator:checked { background: #19D3EE; border: 3px solid #204152; width: 10px; height: 10px; }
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
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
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


def budget_tooltip(result: dict, lang: str) -> str:
    """Explain the core ceiling separately from the displayed whole-file bitrate."""
    budget = result.get("budget_bytes", 0)
    core = result.get("core_bytes")
    if not budget or budget <= 0 or core is None:
        return ""
    excess = result.get("repair_excess_bytes", 0)
    if lang == "zh":
        lines = [f"音频核心流（不含可选元数据） {core:,} / {budget:,} 字节",
                 f"预算剩余 {budget - core:,} 字节"]
        if excess:
            lines.append(f"末步修正前超出 {excess:,} 字节")
    else:
        lines = [f"Core stream (excluding optional metadata) {core:,} / {budget:,} bytes",
                 f"Remaining budget {budget - core:,} bytes"]
        if excess:
            lines.append(f"Over budget before final adjustment by {excess:,} bytes")
    return "\n".join(lines)


def find_cli_binary() -> Optional[Path]:
    exe_name = "flatflac.exe" if os.name == "nt" else "flatflac"
    cands: list[Path] = []
    for r in _app_roots():
        cands.extend([
            r / exe_name,
            r / "dist" / ("win64" if os.name == "nt" else "linux-amd64") / exe_name,
            r.parent / "src" / "native" / "dist" / ("win64" if os.name == "nt" else "linux-amd64") / exe_name,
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
    if n < 1024:
        return f"{n} B"
    if n < 1024 ** 2:
        return f"{n / 1024:.1f} KiB"
    if n < 1024 ** 3:
        return f"{n / 1024 ** 2:.2f} MiB"
    return f"{n / 1024 ** 3:.2f} GiB"


def size_pair(before: int, after: int) -> str:
    left, right = fmt_bytes(before), fmt_bytes(after)
    if before and after and left.split()[-1] == right.split()[-1]:
        left = left.split()[0]
    return f"{left} → {right}"


def size_details(before: int, after: int) -> str:
    return f"{before:,} B → {after:,} B  ({after - before:+,} B)"


def popen_kwargs() -> dict:
    kw: dict = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE, "text": True, "encoding": "utf-8", "errors": "replace"}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NO_WINDOW
    return kw


# =============================================================================
# Shared CPU budget and per-file encoding slots
# =============================================================================
@dataclass
class QueueTask:
    row: int
    src: Path
    dst: Path
    cmd: list[str]
    skip: bool = False


class EncodeWorker(QThread):
    row_started = pyqtSignal(int, int)
    row_done = pyqtSignal(int, dict)

    def __init__(self, tasks: list[QueueTask], slots: list[int]):
        super().__init__()
        self.tasks = iter(tasks)
        self.slots = slots
        self.cancelled = threading.Event()
        self.lock = threading.Lock()
        self.processes = set()

    def stop(self):
        self.cancelled.set()
        with self.lock:
            active = list(self.processes)
        for proc in active:
            try:
                proc.terminate()
            except OSError:
                pass

    def _slot(self, workers):
        while not self.cancelled.is_set():
            with self.lock:
                task = next(self.tasks, None)
            if task is None:
                return
            if task.skip:
                self.row_done.emit(task.row, {"status": "skipped"})
                continue
            cmd = task.cmd.copy()
            cmd[cmd.index("-w") + 1] = str(workers)
            try:
                with self.lock:
                    if self.cancelled.is_set():
                        return
                    proc = subprocess.Popen(cmd, **popen_kwargs())
                    self.processes.add(proc)
                self.row_started.emit(task.row, workers)
                try:
                    # Read both pipes together. A long stderr stream must not stall a job.
                    stdout, stderr = proc.communicate()
                finally:
                    with self.lock:
                        self.processes.discard(proc)
                result = None
                for line in reversed(stdout.splitlines()):
                    if line.lstrip().startswith("{"):
                        result = json.loads(line)
                        break
                if proc.returncode or not isinstance(result, dict):
                    result = {"status": "stopped" if self.cancelled.is_set() else "error",
                              "error": stderr.strip() or (result or {}).get("error") or f"exit {proc.returncode}"}
            except Exception as exc:
                result = {"status": "error", "error": str(exc)}
            result["destination"] = str(task.dst)
            self.row_done.emit(task.row, result)

    def run(self):
        threads = [threading.Thread(target=self._slot, args=(n,)) for n in self.slots]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()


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
# Main FlatFLAC 1.4.0 Window
# =============================================================================
class QCheckBox(BaseCheckBox):
    """Keep the platform's checkbox semantics and draw a DPI-independent tick."""
    def paintEvent(self, event):
        super().paintEvent(event)
        if not self.isChecked():
            return
        opt = QStyleOptionButton()
        self.initStyleOption(opt)
        r = self.style().subElementRect(QStyle.SubElement.SE_CheckBoxIndicator, opt, self)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.translate(r.center())
        painter.setPen(QPen(QColor("#09232F"), 1.9, Qt.PenStyle.SolidLine,
                            Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        painter.drawLine(-4, 0, -1, 3)
        painter.drawLine(-1, 3, 5, -3)
        painter.end()


class DevicePicker(QComboBox):
    def paintEvent(self, event):
        super().paintEvent(event)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        painter.translate(self.width() - 14, self.height() // 2)
        painter.setPen(QPen(QColor("#72D9EA" if self.isEnabled() else "#52647C"), 1.6))
        painter.drawLine(-4, -2, 0, 2)
        painter.drawLine(0, 2, 4, -2)
        painter.end()


class Stepper(QFrame):
    """Allocate separate space to the editor and buttons at any device scale."""
    def __init__(self, spin, width):
        super().__init__()
        self.setObjectName("stepper")
        self.setFocusProxy(spin)
        bar = QHBoxLayout(self)
        bar.setContentsMargins(1, 1, 1, 1)
        bar.setSpacing(0)
        spin.setButtonSymbols(QSpinBox.ButtonSymbols.NoButtons)
        spin.setAlignment(Qt.AlignmentFlag.AlignCenter)
        spin.setFixedWidth(max(width, spin.fontMetrics().horizontalAdvance(
            spin.textFromValue(spin.maximum()) + spin.suffix()) + 10))
        self.minus = QPushButton("−")
        self.plus = QPushButton("+")
        for btn, key, method in ((self.minus, "less", spin.stepDown), (self.plus, "more", spin.stepUp)):
            btn.setObjectName(key)
            btn.setFixedSize(24, 28)
            btn.setFocusPolicy(Qt.FocusPolicy.NoFocus)
            btn.setAutoRepeat(True)
            btn.setAutoRepeatInterval(95)
            btn.clicked.connect(method)
        bar.addWidget(self.minus)
        bar.addWidget(spin)
        bar.addWidget(self.plus)
        self.setFixedSize(self.sizeHint())
        def sync():
            self.minus.setEnabled(spin.value() > spin.minimum())
            self.plus.setEnabled(spin.value() < spin.maximum())
        self.sync = sync
        spin.valueChanged.connect(sync)
        sync()


class FlatFlacWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.lang = "zh"
        self.cli_bin = find_cli_binary()
        self.icon_path = find_icon_path()
        self.hw_devices = self._probe_devices()
        self.queue_items: list[Path] = []
        self._roots: dict[Path, Path] = {}
        self._active: set[int] = set()
        self._busy = False
        self._checking = False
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
        self.chk_all = QCheckBox()
        self.chk_all.clicked.connect(self._check_all)
        self.btn_remove = QPushButton()
        self.btn_remove.setObjectName("ghostBtn")
        self.btn_remove.clicked.connect(self._remove_checked)
        self.btn_remove.setEnabled(False)
        self.btn_q_clear = QPushButton()
        self.btn_q_clear.setObjectName("ghostBtn")
        self.btn_q_files.clicked.connect(self._pick_files)
        self.btn_q_dir.clicked.connect(self._pick_folder)
        self.btn_q_clear.clicked.connect(self._clear_queue)
        q_bar.addWidget(self.btn_q_files)
        q_bar.addWidget(self.btn_q_dir)
        q_bar.addWidget(self.chk_all)
        q_bar.addWidget(self.btn_remove)
        q_bar.addWidget(self.btn_q_clear)


        self.lbl_out_path = QLabel()
        self.lbl_out_path.setObjectName("muted")
        self.btn_out_pick = QPushButton()
        self.btn_out_pick.setObjectName("ghostBtn")
        self.btn_out_pick.clicked.connect(self._pick_out_dir)
        self.chk_inplace = QCheckBox()
        self.chk_inplace.toggled.connect(self._on_inplace_toggled)
        self.btn_reset_out = QPushButton()
        self.btn_reset_out.setObjectName("ghostBtn")
        self.btn_reset_out.clicked.connect(self._reset_out_dir)
        self.lbl_out_path.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
        self.lbl_out_path.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        q_bar.addWidget(self.lbl_out_path, 1)
        q_bar.addWidget(self.btn_out_pick)
        q_bar.addWidget(self.btn_reset_out)
        q_bar.addWidget(self.chk_inplace)
        q_l.addLayout(q_bar)

        self.table = QTableWidget(0, 6)
        self.table.itemChanged.connect(self._on_item_changed)
        self.table.cellDoubleClicked.connect(self._reveal_source)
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
        self.spin_snr.setRange(MIN_CUSTOM_SNR, 96.0)
        self.spin_snr.setSingleStep(1.0)
        self.spin_snr.setValue(55.0)
        self.spin_snr.setSuffix(" dB")
        self.step_snr = Stepper(self.spin_snr, 74)
        self.step_snr.setVisible(False)
        self.spin_snr.valueChanged.connect(self._update_cmd_preview)
        row1.addWidget(self.step_snr)

        self.spin_br = QDoubleSpinBox()
        self.spin_br.setRange(96.0, 3200.0)
        self.spin_br.setSingleStep(20.0)
        self.spin_br.setValue(440.0)
        self.spin_br.setDecimals(0)
        self.spin_br.setSuffix(" kbps")
        self.step_br = Stepper(self.spin_br, 78)
        self.step_br.setVisible(False)
        self.spin_br.valueChanged.connect(self._update_cmd_preview)
        row1.addWidget(self.step_br)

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

        self.cmb_gpu_dev = DevicePicker()
        self.cmb_gpu_dev.setMinimumWidth(225)
        self.cmb_gpu_dev.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Fixed)
        self.cmb_gpu_dev.setMaximumWidth(360)
        self.cmb_gpu_dev.setMinimumContentsLength(20)
        self.cmb_gpu_dev.currentIndexChanged.connect(self._on_gpu_dev_changed)

        for w in (self.lbl_gpu_api, self.btn_api_vk, self.btn_api_cl, self.cmb_gpu_dev):
            w.setVisible(False)
            row2.addWidget(w)

        row2.setStretchFactor(self.cmb_gpu_dev, 1)
        row2.addStretch()
        self.lbl_hw_summary = QLabel()
        self.lbl_hw_summary.setObjectName("muted")
        row2.addWidget(self.lbl_hw_summary)
        cc_l.addLayout(row2)
        self.ctrl_card = ctrl_card
        el.addWidget(ctrl_card)

        # ---- Collapsible Advanced Drawer ----
        self.drawer = QFrame()
        self.drawer.setObjectName("drawer")
        self.drawer.setVisible(False)
        dr_l = QVBoxLayout(self.drawer)
        dr_l.setContentsMargins(14, 11, 14, 11)
        dr_l.setSpacing(8)

        g_adv = QGridLayout()
        g_adv.setHorizontalSpacing(18)
        g_adv.setVerticalSpacing(10)
        self.chk_max_br = QCheckBox()
        self.chk_max_br.toggled.connect(self._on_max_br_toggled)
        self.spin_max_br = QDoubleSpinBox()
        self.spin_max_br.setRange(128.0, 3200.0)
        self.spin_max_br.setValue(520.0)
        self.spin_max_br.setDecimals(0)
        self.step_max_br = Stepper(self.spin_max_br, 50)
        self.step_max_br.setEnabled(False)
        self.spin_max_br.valueChanged.connect(self._update_cmd_preview)

        self.lbl_jobs = QLabel()
        self.lbl_jobs.setObjectName("muted")
        self.spin_jobs = QSpinBox()
        self.spin_jobs.setRange(1, 16)
        self.spin_jobs.setValue(min(2, os.cpu_count() or 1))
        self.step_jobs = Stepper(self.spin_jobs, 34)
        self.spin_jobs.valueChanged.connect(self._update_cmd_preview)

        self.lbl_workers = QLabel()
        self.lbl_workers.setObjectName("muted")
        self.spin_workers = QSpinBox()
        self.spin_workers.setRange(1, 32)
        self.spin_workers.setValue(min(os.cpu_count() or 8, 8))
        self.step_workers = Stepper(self.spin_workers, 34)
        self.spin_workers.valueChanged.connect(self._update_budget)
        self.spin_jobs.setMaximum(min(16, self.spin_workers.value()))

        self.lbl_budget = QLabel()
        self.lbl_budget.setObjectName("muted")
        g_adv.addWidget(self.lbl_budget, 0, 3)
        g_adv.setColumnStretch(3, 1)
        for col, (label, field) in enumerate(((self.chk_max_br, self.step_max_br),
                (self.lbl_jobs, self.step_jobs), (self.lbl_workers, self.step_workers))):
            section = QHBoxLayout()
            section.setSpacing(8)
            section.addWidget(label)
            section.addWidget(field)
            section.addStretch(1)
            g_adv.addLayout(section, 0, col)
            g_adv.setColumnStretch(col, 1)

        self.chk_rec = QCheckBox(); self.chk_rec.setChecked(True)
        self.chk_smaller = QCheckBox(); self.chk_smaller.setChecked(True)
        self.chk_skip = QCheckBox()
        self.chk_force = QCheckBox()
        self.chk_dry = QCheckBox()
        self.chk_nometa = QCheckBox()
        self.chk_notag = QCheckBox()
        self.chk_force.setObjectName("overwrite")
        self.chk_inplace.setObjectName("overwrite")
        # CLI resolves --skip-existing before --force. Never display contradictory choices.
        self.chk_skip.toggled.connect(lambda on: on and self.chk_force.setChecked(False))
        self.chk_force.toggled.connect(lambda on: on and self.chk_skip.setChecked(False))
        for i, c in enumerate((self.chk_rec, self.chk_smaller, self.chk_skip, self.chk_force,
                               self.chk_dry, self.chk_nometa, self.chk_notag)):
            c.toggled.connect(self._update_cmd_preview)
            g_adv.addWidget(c, 1 + i // 4, i % 4, Qt.AlignmentFlag.AlignLeft)
        dr_l.addLayout(g_adv)

        cmd_row = QHBoxLayout()
        cmd_row.setSpacing(8)
        self.txt_cmd = QLineEdit()
        self.txt_cmd.setReadOnly(True)
        self.txt_cmd.setLayoutDirection(Qt.LayoutDirection.LeftToRight)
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
        self.btn_em_files.setText(t("add_files"))
        self.btn_em_dir.setText(t("add_folder"))
        self.btn_q_files.setText(t("add_files"))
        self.btn_q_dir.setText(t("add_folder"))
        self.btn_q_clear.setText(t("clear"))
        self.btn_reset_out.setText(t("reset"))
        self.chk_all.setText(t("select_all"))
        self.btn_remove.setText(t("remove"))
        self.btn_reset_out.setToolTip("恢复到来源目录下的 flatflac_output" if self.lang == "zh" else "Restore flatflac_output inside the source directory")
        self.btn_remove.setToolTip("只移除列表项，保留源文件" if self.lang == "zh" else "Remove entries from the queue only. Keep originals.")
        self.spin_snr.setToolTip("30.79 dB 为量化噪声估算值。整曲实际 SNR 可能更高。" if self.lang == "zh" else "30.79 dB is a quantization estimate. Actual whole-track SNR can be higher.")
        self.btn_out_pick.setText(t("choose_out"))
        self.chk_inplace.setToolTip("直接替换源文件。保留原件请关闭此项。" if self.lang == "zh" else "Replace the source file. Leave off to keep the original.")
        self.chk_inplace.setText("原地覆盖" if self.lang == "zh" else "In-place")
        self._refresh_out_label()

        self.table.setHorizontalHeaderLabels([
            t("col_file"), t("col_size"), t("col_br"), t("col_snr"), t("col_speed"), t("col_status")
        ])

        for row in range(self.table.rowCount()):
            item = self.table.item(row, 5)
            if item:
                for key in ("st_wait", "st_run", "st_ok", "st_skip", "st_dry", "st_err"):
                    if item.text() in (I18N["en"][key], I18N["zh"][key]):
                        item.setText(t(key))
                        break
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
        self.cmb_gpu_dev.setAccessibleName(t("gpu_dev"))
        self.chk_rec.setText(t("recursive"))
        self.chk_smaller.setText(t("keep_smaller"))
        self.chk_skip.setText(t("skip_existing"))
        self.chk_force.setText(t("force"))
        self.chk_force.setToolTip("允许覆盖已有输出，并跳过重复压缩保护。原地修改源文件需另选“原地覆盖”。"
            if self.lang == "zh" else "Overwrite existing outputs and bypass the re-encoding guard. Replacing the source requires In-place.")
        self.chk_rec.setToolTip("添加文件夹时展开子目录，已添加的曲目不受影响" if self.lang == "zh" else "Include subfolders on import. Existing queue entries stay unchanged.")
        self.lbl_jobs.setToolTip("同时处理的文件数，最多等于总线程数" if self.lang == "zh" else "Simultaneous tracks, limited by the total thread budget.")
        self.lbl_workers.setToolTip("所有并行曲目共享的 CPU 工作线程上限" if self.lang == "zh" else "CPU worker budget shared across all simultaneous tracks.")
        for spin, label in ((self.spin_jobs, self.lbl_jobs), (self.spin_workers, self.lbl_workers),
                            (self.spin_max_br, self.chk_max_br)):
            spin.setAccessibleName(label.text())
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
        self._update_cmd_preview()

    def _switch_page(self, idx: int):
        self.stack.setCurrentIndex(idx)
        self.btn_adv.setVisible(idx == 0)

    def _toggle_advanced(self, on: bool):
        self.drawer.setVisible(on)

    def _on_preset_changed(self, idx: int):
        self.step_snr.setVisible(idx == 3)
        self.step_br.setVisible(idx == 4)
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
        self.cmb_gpu_dev.setToolTip(self.cmb_gpu_dev.currentText())
        self._update_cmd_preview()

    def _refresh_gpu_combo(self):
        mode = self.hw_grp.checkedId()
        combo = self.cmb_gpu_dev
        combo.setVisible(mode != 1)
        self.lbl_hw_summary.setVisible(mode != 2)
        if mode == 1:
            self.lbl_hw_summary.setText("CPU (AVX2 + FMA3)")
            return
        api = ("vulkan" if self.hw_devices.get("vulkan") else "opencl") if mode == 0 else (
            "vulkan" if self.btn_api_vk.isChecked() else "opencl")
        devices = self.hw_devices.get(api, [])
        previous = combo.currentData()
        combo.blockSignals(True)
        combo.clear()
        for i, name in enumerate(devices):
            combo.addItem(f"{i} · {name}", (name, i))
            combo.setItemData(i, name, Qt.ItemDataRole.ToolTipRole)
        if not devices:
            combo.addItem(self.tr_s("gpu_none"))
        elif mode == 2 and previous:
            name, index = previous
            if index < len(devices) and devices[index] == name:
                combo.setCurrentIndex(index)
            elif name in devices:
                combo.setCurrentIndex(devices.index(name))
        combo.setEnabled(mode == 2 and bool(devices))
        hint = ("切换到显卡 GPU 后可选择设备" if self.lang == "zh" else "Switch to GPU to select a device.")
        combo.setToolTip(combo.currentText() + ("\n" + hint if mode == 0 else ""))
        combo.blockSignals(False)
        if mode == 0:
            api_label = "Vulkan" if api == "vulkan" else "OpenCL"
            self.lbl_hw_summary.setText(("Auto · " + api_label) if devices else "Auto · CPU")
            self.lbl_hw_summary.setToolTip("短于 15 秒的音频自动使用 CPU" if self.lang == "zh" else "Auto uses CPU below 15 seconds.")

    def _on_max_br_toggled(self, on: bool):
        self.step_max_br.setEnabled(on)
        self._update_cmd_preview()

    def _on_inplace_toggled(self, on: bool):
        self.in_place = on
        self.btn_out_pick.setEnabled(not on and not self._busy)
        self._refresh_out_label()
        self._update_cmd_preview()

    def _reset_out_dir(self):
        self.custom_out_dir = None
        self.chk_inplace.setChecked(False)
        self._refresh_out_label()
        self._update_cmd_preview()

    def _refresh_out_label(self):
        label = self.tr_s("out_auto")
        if self.in_place:
            label = self.tr_s("out_inplace")
        elif self.custom_out_dir:
            label = self.tr_s("out_custom") + str(self.custom_out_dir)
        self.btn_reset_out.setEnabled(not self._busy and (self.in_place or self.custom_out_dir is not None))
        self.lbl_out_path.setToolTip(label)
        if self.lbl_out_path.width() < 145 and not self.custom_out_dir and not self.in_place:
            label = DEFAULT_FOLDER
        self.lbl_out_path.setText(self.lbl_out_path.fontMetrics().elidedText(
            label, Qt.TextElideMode.ElideMiddle, max(0, self.lbl_out_path.width())))

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if hasattr(self, "btn_reset_out"):
            QTimer.singleShot(0, self._refresh_out_label)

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

    def _import_files(self, paths):
        for src in paths:
            if src.is_file() and src.suffix.lower() in AUDIO_EXTS:
                yield src, None
            elif src.is_dir():
                for parent, dirs, names in os.walk(src):
                    dirs[:] = sorted(name for name in dirs if
                        name.casefold() not in (DEFAULT_FOLDER, "flatflac_out")
                        and not (Path(parent) / name).is_symlink()
                        and (not self.custom_out_dir or (Path(parent) / name).resolve() != self.custom_out_dir.resolve()))
                    for name in sorted(names):
                        path = Path(parent) / name
                        if path.suffix.lower() in AUDIO_EXTS and path.is_file():
                            yield path, src
                    if not self.chk_rec.isChecked():
                        break

    def _add_paths(self, paths: list[Path]):
        if self._busy:
            return
        existing = {p.resolve() for p in self.queue_items}
        self.table.setUpdatesEnabled(False)
        self._checking = True
        try:
            for p, root in self._import_files(paths):
                key = p.resolve()
                if key in existing:
                    continue
                try:
                    size = p.stat().st_size
                except OSError:
                    continue
                if root:
                    self._roots[p] = root
                self.queue_items.append(p)
                existing.add(key)
                row = self.table.rowCount()
                self.table.insertRow(row)
                label = str(p.relative_to(root)) if root else p.name
                item = QTableWidgetItem(label)
                item.setData(Qt.ItemDataRole.UserRole, label)
                item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
                item.setCheckState(Qt.CheckState.Unchecked)
                item.setToolTip(self._source_tip(p))
                self.table.setItem(row, 0, item)
                self.table.setItem(row, 1, QTableWidgetItem(fmt_bytes(size)))
                for c in (2, 3, 4):
                    self.table.setItem(row, c, QTableWidgetItem("—"))
                self.table.setItem(row, 5, QTableWidgetItem(self.tr_s("st_wait")))
        finally:
            self.table.setUpdatesEnabled(True)
            self._checking = False
        if self.queue_items:
            self.queue_stack.setCurrentIndex(1)
            self.drop_card.setObjectName("card")
            self.drop_card.style().polish(self.drop_card)
            self._sync_checks()
            QTimer.singleShot(0, self._refresh_out_label)
            self._update_cmd_preview()
        else:
            self.lbl_status.setText(self.tr_s("empty_folder"))

    def _checked_rows(self):
        return [i for i in range(self.table.rowCount())
                if self.table.item(i, 0).checkState() == Qt.CheckState.Checked]

    def _on_item_changed(self, item):
        if not self._checking and item.column() == 0:
            self._sync_checks()

    def _sync_checks(self):
        count = len(self._checked_rows())
        self.chk_all.setChecked(bool(count) and count == self.table.rowCount())
        self.btn_remove.setEnabled(not self._busy and count > 0)

    def _check_all(self, on):
        self._checking = True
        try:
            for row in range(self.table.rowCount()):
                self.table.item(row, 0).setCheckState(Qt.CheckState.Checked if on else Qt.CheckState.Unchecked)
        finally:
            self._checking = False
        self._sync_checks()

    def _remove_checked(self):
        if self._busy:
            return
        rows = self._checked_rows()
        for row in reversed(rows):
            self._roots.pop(self.queue_items.pop(row), None)
            self.table.removeRow(row)
        if not self.queue_items:
            self._clear_queue()
        else:
            self.prog.setValue(0)
            self._sync_checks()
            self._update_cmd_preview()
        self.lbl_status.setText(self.tr_s("removed").format(count=len(rows)))

    def _clear_queue(self):
        if self._busy:
            return
        self.queue_items.clear()
        self._roots.clear()
        self.table.setRowCount(0)
        self._sync_checks()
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
        device = self.cmb_gpu_dev.currentData()
        if hw_id == 2 and device and device[1] > 0:
            flags += ["--device", str(device[1])]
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
        root = self._roots.get(src)
        if root:
            base = self.custom_out_dir / root.name if self.custom_out_dir else root / DEFAULT_FOLDER
            return base / src.relative_to(root).with_suffix(".flac")
        return (self.custom_out_dir or src.parent / DEFAULT_FOLDER) / (src.stem + ".flac")

    def _update_budget(self):
        self.spin_jobs.setMaximum(min(16, self.spin_workers.value()))
        self.step_jobs.sync()
        self._update_cmd_preview()

    def _slots(self):
        total = self.spin_workers.value()
        jobs = min(self.spin_jobs.value(), total, max(1, len(self.queue_items)))
        share, extra = divmod(total, jobs)
        return [share + int(i < extra) for i in range(jobs)]

    def _build_cmd_for(self, src: Path, dst: Path) -> list[str]:
        cmd = [str(self.cli_bin or "flatflac"), str(src)]
        cmd.extend(["--in-place"] if self.in_place else ["-o", str(dst)])
        flags = self._mode_flags()
        if "-w" in flags:
            i = flags.index("-w")
            del flags[i:i+2]
        return cmd + flags + ["-w", str(self._slots()[0]), "--json"]

    def _plan(self, preview=False):
        tasks, renamed = [], []
        inputs = {src.resolve() for src in self.queue_items}
        claimed = set()
        for row, src in enumerate(self.queue_items):
            dst = original = self._resolve_dst(src)
            skip = False
            if not self.in_place:
                name = dst.resolve()
                if self.chk_skip.isChecked() and (name in claimed or dst.exists()):
                    skip = True
                else:
                    serial = 0
                    while (name in inputs or name in claimed or dst.is_dir()
                           or (os.path.lexists(dst) and not self.chk_force.isChecked())):
                        serial += 1
                        dst = original.with_name(f"{original.stem} ({serial}){original.suffix}")
                        name = dst.resolve()
                    if serial:
                        renamed.append((src, dst))
                claimed.add(name)
            tasks.append(QueueTask(row, src, dst, self._build_cmd_for(src, dst), skip))
            if preview:
                break
        return tasks, renamed

    def _confirm_names(self, renamed):
        box = QMessageBox(self)
        if hasattr(QMessageBox, "Option"):
            box.setOption(QMessageBox.Option.DontUseNativeDialog)
        box.setWindowTitle(self.tr_s("conflict_title"))
        box.setIcon(QMessageBox.Icon.Information)
        box.setTextFormat(Qt.TextFormat.PlainText)
        box.setText(self.tr_s("conflict").format(count=len(renamed)))
        box.setInformativeText("\n".join(f"{src.name} → {dst.name}" for src, dst in renamed[:4]))
        box.setDetailedText("\n".join(f"{src} → {dst}" for src, dst in renamed))
        box.setStandardButtons(QMessageBox.StandardButton.Ok | QMessageBox.StandardButton.Cancel)
        box.setDefaultButton(QMessageBox.StandardButton.Ok)
        box.button(QMessageBox.StandardButton.Ok).setText("继续编码" if self.lang == "zh" else "Continue")
        box.button(QMessageBox.StandardButton.Cancel).setText("取消" if self.lang == "zh" else "Cancel")
        # Qt resets its built-in detail button label each time the panel toggles.
        for button in box.buttons():
            if box.buttonRole(button) == QMessageBox.ButtonRole.ActionRole:
                def update_details_label(_checked=False, btn=button):
                    from PyQt6.QtWidgets import QTextEdit
                    panel = box.findChild(QTextEdit)
                    opened = panel is not None and panel.isVisible()
                    labels = ("显示详情", "收起详情") if self.lang == "zh" else ("Show details", "Hide details")
                    btn.setText(labels[int(opened)])
                button.clicked.connect(update_details_label)
                update_details_label()
        return box.exec() == QMessageBox.StandardButton.Ok

    def _update_cmd_preview(self):
        slots = self._slots()
        counts = " + ".join(f"{slots.count(n)} × {n}" for n in sorted(set(slots), reverse=True))
        self.lbl_budget.setText(("曲数 × 线程   " if self.lang == "zh" else "Jobs × threads   ") + counts)
        if self.queue_items:
            cmd = self._plan(preview=True)[0][0].cmd
        else:
            cmd = ["flatflac", "<input.flac>", "-o", "<output.flac>"] + self._mode_flags()
        quote = subprocess.list2cmdline if os.name == "nt" else shlex.join
        self._full_command = quote(cmd)
        self.txt_cmd.setText(quote([Path(cmd[0]).name, *cmd[1:]]))
        self.txt_cmd.setCursorPosition(0)
        self.txt_cmd.setToolTip(self._full_command)

    def _copy_cmd(self):
        QApplication.clipboard().setText(self._full_command)
        self.btn_copy.setText(self.tr_s("copied"))
        QTimer.singleShot(1200, lambda: self.btn_copy.setText(self.tr_s("copy_cmd")))

    # =========================================================================
    # Encoding Execution
    # =========================================================================
    def _on_start_stop(self):
        if self._busy:
            self.btn_start.setEnabled(False)
            self.worker.stop()
            return
        if not self.cli_bin:
            self.lbl_status.setText(self.tr_s("no_cli"))
            return
        if not self.queue_items:
            self._pick_files()
            return

        try:
            tasks, renamed = self._plan()
            if renamed and not self.chk_dry.isChecked() and not self._confirm_names(renamed):
                return
            if not self.chk_dry.isChecked():
                for parent in {task.dst.parent for task in tasks if not task.skip}:
                    parent.mkdir(parents=True, exist_ok=True)
        except (OSError, RuntimeError) as error:
            QMessageBox.warning(self, "FlatFLAC", str(error))
            return
        for task in tasks:
            item = self.table.item(task.row, 0)
            label = item.data(Qt.ItemDataRole.UserRole)
            if not task.skip and task.dst != self._resolve_dst(task.src):
                label += f"   →   {task.dst.name}"
            self._checking = True
            item.setText(label)
            item.setToolTip(f"{self._source_tip(task.src)}\n→ {task.dst}")
            self._checking = False
            try:
                size = task.src.stat().st_size
            except OSError:
                size = 0
            self.table.setItem(task.row, 1, QTableWidgetItem(fmt_bytes(size)))
            for col in (2, 3, 4):
                self.table.setItem(task.row, col, QTableWidgetItem("—"))
            self.table.setItem(task.row, 5, QTableWidgetItem(self.tr_s("st_wait")))
        self.lbl_status.setToolTip("")
        self.last_out_dir = tasks[0].dst.parent
        self._active.clear()
        self._set_busy(True)
        self.btn_open_out.setEnabled(False)
        self.run_stats = {"ok": 0, "done": 0, "tot": len(tasks), "orig_b": 0, "out_b": 0, "rts": []}
        self.prog.setMaximum(len(tasks))
        self.prog.setValue(0)
        self.btn_start.setObjectName("stopBtn")
        self.btn_start.style().polish(self.btn_start)
        self.btn_start.setText(self.tr_s("stop"))
        self._progress()

        self.worker = EncodeWorker(tasks, self._slots())
        self.worker.row_started.connect(self._on_row_started)
        self.worker.row_done.connect(self._on_row_done)
        self.worker.finished.connect(self._on_all_finished)
        self.worker.start()

    def _set_busy(self, busy):
        self._busy = busy
        for w in (self.btn_q_files, self.btn_q_dir, self.btn_q_clear, self.chk_all,
                  self.chk_inplace, self.drawer, self.ctrl_card, self.btn_tab_an):
            w.setEnabled(not busy)
        self.btn_out_pick.setEnabled(not busy and not self.in_place)
        self._refresh_out_label()
        self._sync_checks()

    def closeEvent(self, event):
        if self._busy or (self.an_worker and self.an_worker.isRunning()):
            event.ignore()
            self.lbl_status.setText("请先停止任务或等待处理完成" if self.lang == "zh" else "Stop or finish current tasks before closing.")
            return
        super().closeEvent(event)

    def _progress(self):
        self.lbl_status.setText(self.tr_s("active").format(active=len(self._active),
                                done=self.run_stats["done"], tot=self.run_stats["tot"]))

    def _on_row_started(self, row, workers):
        self._active.add(row)
        it = QTableWidgetItem(self.tr_s("st_run"))
        it.setToolTip(f"CPU × {workers}")
        it.setForeground(QColor("#22D3EE"))
        self.table.setItem(row, 5, it)
        self._progress()

    def _on_row_done(self, row: int, res: dict):
        self._active.discard(row)
        self.run_stats["done"] += 1
        self.prog.setValue(self.run_stats["done"])
        st = res.get("status", "error")

        if st == "ok":
            self.run_stats["ok"] += 1
            ob = int(res.get("orig_bytes", 0))
            nb = int(res.get("out_bytes", 0))
            self.run_stats["orig_b"] += ob
            self.run_stats["out_b"] += nb
            if ob and nb:
                sizes = QTableWidgetItem(size_pair(ob, nb))
                sizes.setToolTip(size_details(ob, nb))
                self.table.setItem(row, 1, sizes)
            rt = float(res.get("total_rt", 0.0))
            if rt > 0:
                self.run_stats["rts"].append(rt)

            if "batch_tot" in res:
                self.table.setItem(row, 2, QTableWidgetItem(f"{res['batch_ok']}/{res['batch_tot']}"))
                self.table.setItem(row, 3, QTableWidgetItem("—"))
            else:
                kbps = res.get("out_kbps", 0.0)
                sav = res.get("savings_pct", 0.0)
                rate_item = QTableWidgetItem(f"{kbps:.1f}k ({-sav:+.1f}%)")
                rate_item.setToolTip(budget_tooltip(res, self.lang))
                self.table.setItem(row, 2, rate_item)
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
        elif st == "stopped":
            self.table.setItem(row, 5, QTableWidgetItem(self.tr_s("st_stop")))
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

        self._progress()

    def _on_all_finished(self):
        self._set_busy(False)
        self.btn_start.setEnabled(True)
        ok_cnt = self.run_stats["ok"]
        self.btn_start.setObjectName("primaryBtn")
        self.btn_start.style().polish(self.btn_start)
        self.btn_start.setText(self.tr_s("start"))
        if self.last_out_dir and self.last_out_dir.exists():
            self.btn_open_out.setEnabled(True)

        if self.worker.cancelled.is_set():
            self.lbl_status.setText(self.tr_s("cancelled").format(**self.run_stats))
            return
        ob = self.run_stats["orig_b"]
        nb = self.run_stats["out_b"]
        comparison = ""
        if ob and nb:
            comparison = f" · {size_pair(ob, nb)} ({(nb - ob) / ob:+.1%})"
            self.lbl_status.setToolTip(size_details(ob, nb))
        rts = self.run_stats["rts"]
        mean_rt = (sum(rts) / len(rts)) if rts else 0.0
        self.lbl_status.setText(
            self.tr_s("done_summary").format(ok=ok_cnt, tot=self.run_stats["tot"], comparison=comparison, rt=mean_rt)
        )

    def _source_tip(self, src):
        hint = "双击打开源文件所在文件夹" if self.lang == "zh" else "Double-click to open the source folder"
        return f"{src}\n{hint}"

    def _reveal_source(self, row: int, _column: int):
        if not 0 <= row < len(self.queue_items):
            return
        src = self.queue_items[row].absolute()
        if src.parent.is_dir():
            if src.is_file() and (os.name == "nt" or sys.platform == "darwin"):
                try:
                    if os.name == "nt":
                        explorer = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "explorer.exe"
                        subprocess.Popen([str(explorer), "/select,", str(src)])
                    else:
                        subprocess.Popen(["open", "-R", str(src)])
                    return
                except OSError:
                    pass
            if QDesktopServices.openUrl(QUrl.fromLocalFile(str(src.parent))):
                return
        msg = "无法打开源文件夹" if self.lang == "zh" else "Cannot open source folder"
        self.lbl_status.setText(f"{msg} · {src.parent}")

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
    if "--english" in sys.argv and win.lang != "en":
        win._toggle_lang()
    win.show()

    # Optional automated screenshot mode for CI/visual QA: --screenshot <enc.png> <an.png>
    if "--screenshot" in sys.argv:
        idx = sys.argv.index("--screenshot")
        out_enc = sys.argv[idx + 1] if idx + 1 < len(sys.argv) else "gui_140_encode.png"
        out_an = sys.argv[idx + 2] if idx + 2 < len(sys.argv) else "gui_140_analyze.png"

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
