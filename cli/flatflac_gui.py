"""FlatFLAC PyQt6 GUI — clean, windowless desktop front-end supporting every flatflac CLI flag."""
from __future__ import annotations

import json
import time
import os
import shlex
import subprocess
import sys
from pathlib import Path
from typing import Optional

from PyQt6.QtCore import QStandardPaths, QLocale, QTimer, QSettings, Qt, QThread, pyqtSignal
from PyQt6.QtGui import QIcon, QPainter, QPen, QPixmap, QColor, QDragEnterEvent, QDropEvent, QFont
from PyQt6.QtWidgets import (
    QApplication,
    QButtonGroup,
    QCheckBox,
    QComboBox,
    QDoubleSpinBox,
    QFileDialog,
    QFormLayout,
    QFrame,
    QGridLayout,
    QGroupBox,
    QHBoxLayout,
    QHeaderView,
    QLabel,
    QLineEdit,
    QMainWindow,
    QMessageBox,
    QPlainTextEdit,
    QProgressBar,
    QPushButton,
    QRadioButton,
    QSpinBox,
    QTableWidget,
    QTableWidgetItem,
    QTabWidget,
    QVBoxLayout,
    QWidget,
)

REPO_ROOT = Path(__file__).resolve().parents[1]
CLI_SCRIPT = REPO_ROOT / "flatflac.py"
if not CLI_SCRIPT.is_file():
    CLI_SCRIPT = REPO_ROOT / "cli" / "flatflac.py"
VERSION = "1.2.0"
PORTABLE = (REPO_ROOT / "PORTABLE.md").is_file()

def music_directory() -> Path:
    music = QStandardPaths.writableLocation(QStandardPaths.StandardLocation.MusicLocation)
    return Path(music) if music else Path.home() / "Music"


def _icon():
    pix = QPixmap(64, 64)
    pix.fill(Qt.GlobalColor.transparent)
    pen = QPainter(pix)
    pen.setRenderHint(QPainter.RenderHint.Antialiasing)
    pen.setPen(Qt.PenStyle.NoPen)
    pen.setBrush(QColor("#254aca"))
    pen.drawRoundedRect(1,1,62,62,15,15)
    for j, height in enumerate([12,26,42,20,30,10]):
        pen.setPen(QPen(QColor("#ffc16b" if j==4 else "white"), 4, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        pen.drawLine(12+8*j,32-height//2,12+8*j,32+height//2)
    pen.end()
    return QIcon(pix)

STYLE_SHEET = """
QWidget {
    background-color: #f6f8fb;
    color: #1e2d3b;
    font-family: "Microsoft YaHei UI", "Segoe UI", "Hiragino Sans", sans-serif;
    font-size: 13px;
}
QLabel, QCheckBox, QRadioButton {
    background: transparent;
}
QCheckBox::indicator, QRadioButton::indicator {
    border: 1px solid #92a3ba; width: 14px; height: 14px;
    background: white; border-radius: 3px;
}
QRadioButton::indicator { border-radius: 8px; }
QCheckBox::indicator:checked, QRadioButton::indicator:checked { background: #305ad2; border: 2px solid #cad9ff; width: 12px; height: 12px; }
QCheckBox:disabled, QRadioButton:disabled { color: #8594ae; }
QPushButton#dangerBtn:disabled { background: #eef2fa; border-color: #d9e1ef; color: #7788a1; }
QTableWidget {alternate-background-color:#f0f4fd;}
QLabel#brand {font-size: 21px; font-weight: 700; color: #162951;}
QLabel#hint {color: #5a6d7e; font-size: 12px;}
QGroupBox {
    background-color: #ffffff;
    border: 1px solid #dde5ee;
    border-radius: 10px;
    margin-top: 10px;
    padding: 12px 14px 10px 14px;
    font-weight: 600;
    color: #132f45;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 5px;
    color: #132f45;
}
QTabWidget::pane {
    background-color: #ffffff;
    border: 1px solid #dde5ee;
    border-radius: 10px;
    padding: 8px;
}
QTabBar::tab {
    background: #eef3f9;
    color: #344a5e;
    border: 1px solid #dde5ee;
    border-bottom: none;
    border-top-left-radius: 8px;
    border-top-right-radius: 8px;
    padding: 6px 14px;
    margin-right: 4px;
    font-weight: 600;
}
QTabBar::tab:selected {
    background: #ffffff;
    color: #132f45;
}
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background-color: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    padding: 5px 8px;
    color: #1e2d3b;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
    border: 1px solid #2457b5;
}
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
    background-color: #f1f5f9;
    color: #94a3b8;
}
QPushButton {
    background-color: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    padding: 6px 14px;
    color: #1e2d3b;
    font-weight: 600;
}
QPushButton:hover:enabled {
    background-color: #eef3f9;
    border-color: #94a3b8;
}
QPushButton:disabled {
    color: #94a3b8;
    background-color: #f1f5f9;
}
QPushButton#primaryBtn {
    background-color: #2457b5;
    border: 1px solid #2457b5;
    color: #ffffff;
    padding: 8px 22px;
    font-size: 14px;
}
QPushButton#primaryBtn:hover:enabled {
    background-color: #1d4694;
}
QPushButton#primaryBtn:disabled {
    background-color: #93b0e2;
    border-color: #93b0e2;
    color: #ffffff;
}
QPushButton#dangerBtn {
    background-color: #fff5f5;
    border: 1px solid #e0a0a0;
    color: #b42318;
    padding: 8px 18px;
    font-size: 14px;
}
QPushButton#dangerBtn:hover:enabled {
    background-color: #fee2e2;
}
QTableWidget {
    background-color: #ffffff;
    border: 1px solid #dde5ee;
    border-radius: 8px;
    gridline-color: #eef2f6;
}
QHeaderView::section {
    background-color: #eef3f9;
    color: #132f45;
    border: none;
    border-bottom: 1px solid #dde5ee;
    padding: 6px 8px;
    font-weight: 600;
}
QProgressBar {
    border: 1px solid #dde5ee;
    border-radius: 6px;
    background-color: #eef3f9;
    text-align: center;
    color: #132f45;
    font-weight: 600;
    min-height: 20px;
}
QProgressBar::chunk {
    background-color: #2457b5;
    border-radius: 5px;
}
QFrame#dropZone {
    background-color: #f8fbff;
    border: 1px dashed #93b0e2;
    border-radius: 8px;
}
"""


def _is_zh_locale() -> bool:
    return QLocale.system().name().lower().startswith("zh")


def _find_python_for_cli() -> str:
    bundled = REPO_ROOT / "runtime" / "python.exe"
    if os.name == "nt" and bundled.is_file():
        return str(bundled)
    exe = Path(sys.executable)
    if exe.name.lower() == "pythonw.exe":
        cand = exe.with_name("python.exe")
        if cand.exists():
            return str(cand)
    return str(exe)


class EncodeWorker(QThread):
    record_ready = pyqtSignal(dict)
    log_line = pyqtSignal(str)
    finished_run = pyqtSignal(int, str)

    def __init__(self, cli_args: list[str], cwd: Path):
        super().__init__()
        self.cli_args = cli_args
        self.cwd = cwd
        self._proc: Optional[subprocess.Popen] = None
        self._cancelled = False

    def cancel(self) -> None:
        self._cancelled = True
        if self._proc and self._proc.poll() is None:
            try:
                self._proc.terminate()
            except Exception:
                pass

    def run(self) -> None:
        py = _find_python_for_cli()
        cmd = [py, "-B", "-u", "-X", "utf8", str(CLI_SCRIPT), *self.cli_args]
        if self._cancelled:
            self.finished_run.emit(-1, "cancelled")
            return
        env = os.environ.copy()
        env["PYTHONIOENCODING"] = "utf-8"
        env["PYTHONUTF8"] = "1"
        pp = [str(REPO_ROOT)]
        if env.get("PYTHONPATH"):
            pp.append(env["PYTHONPATH"])
        env["PYTHONPATH"] = os.pathsep.join(pp)

        kwargs: dict = {
            "stdout": subprocess.PIPE,
            "stderr": subprocess.PIPE,
            "text": True,
            "encoding": "utf-8",
            "errors": "replace",
            "bufsize": 1,
            "cwd": str(self.cwd),
            "env": env,
        }
        if os.name == "nt":
            kwargs["creationflags"] = subprocess.CREATE_NO_WINDOW

        try:
            self._proc = subprocess.Popen(cmd, **kwargs)
            if self._cancelled:
                self.cancel()
        except Exception as exc:
            self.finished_run.emit(4, f"Failed to start CLI: {exc}")
            return

        # Drain stderr in a helper thread so pipes never deadlock
        import threading

        stderr_lines: list[str] = []

        def _read_stderr():
            assert self._proc and self._proc.stderr
            for line in self._proc.stderr:
                s = line.rstrip("\r\n")
                if s:
                    stderr_lines.append(s)
                    self.log_line.emit(s)

        t_err = threading.Thread(target=_read_stderr, daemon=True)
        t_err.start()

        assert self._proc.stdout
        for line in self._proc.stdout:
            s = line.strip()
            if not s:
                continue
            try:
                obj = json.loads(s)
                if isinstance(obj, dict):
                    self.record_ready.emit(obj)
                    continue
            except Exception:
                pass
            self.log_line.emit(s)

        rc = self._proc.wait()
        t_err.join(timeout=2.0)
        if self._cancelled:
            self.finished_run.emit(-1, "cancelled")
        else:
            last_err = stderr_lines[-1] if stderr_lines else ""
            self.finished_run.emit(rc, last_err)


class FlatFLACWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.settings = QSettings("FlatFLAC", "FlatFLAC-GUI")
        self.lang = self.settings.value("lang", "zh" if _is_zh_locale() else "en")
        self.worker: Optional[EncodeWorker] = None
        self.results: list[dict] = []

        self.setAcceptDrops(True)
        self.setWindowIcon(_icon())
        self._clock = QTimer(self)
        self._clock.timeout.connect(self._tick)
        self._closing = False
        self._last_path = ""
        self.resize(968, 745)
        self.setMinimumSize(820, 620)
        self.setStyleSheet(STYLE_SHEET)

        self._build_ui()
        self._load_settings()
        self._apply_lang()
        self._sync_mode_controls()
        self._update_cmd_preview()

    def _tick(self):
        seconds = int(time.monotonic() - self._started)
        self.lbl_status.setText(self._tr(f"处理中   ·   {seconds//60:02d}:{seconds%60:02d}   ·   已完成 {len(self.results)} 项",f"Encoding   ·   {seconds//60:02d}:{seconds%60:02d}   ·   {len(self.results)} finished"))

    def _tr(self, zh: str, en: str) -> str:
        return zh if self.lang == "zh" else en

    def _build_ui(self) -> None:
        root = QWidget()
        self.setCentralWidget(root)
        main = QVBoxLayout(root)
        main.setContentsMargins(16, 14, 16, 14)
        main.setSpacing(10)

        # Header
        hdr = QHBoxLayout()
        title_box = QVBoxLayout()
        title_box.setSpacing(2)
        logo = QLabel()
        logo.setPixmap(self.windowIcon().pixmap(40,40))
        hdr.addWidget(logo)
        self.lbl_title = QLabel()
        self.lbl_title.setObjectName("brand")
        tf = QFont()
        tf.setPointSize(15)
        tf.setBold(True)
        self.lbl_title.setFont(tf)
        self.lbl_subtitle = QLabel()
        self.lbl_subtitle.setObjectName("hint")
        title_box.addWidget(self.lbl_title)
        title_box.addWidget(self.lbl_subtitle)
        hdr.addLayout(title_box, 1)

        self.btn_lang = QPushButton()
        self.btn_lang.clicked.connect(self._toggle_lang)
        hdr.addWidget(self.btn_lang)
        main.addLayout(hdr)

        # I/O group (supports drag & drop)
        self.grp_io = QGroupBox()
        io_layout = QVBoxLayout(self.grp_io)
        io_layout.setSpacing(8)

        in_row = QHBoxLayout()
        self.lbl_input = QLabel()
        self.lbl_input.setFixedWidth(74)
        self.edit_input = QLineEdit()
        self.edit_input.textChanged.connect(self._on_input_changed)
        self.btn_pick_file = QPushButton()
        self.btn_pick_file.clicked.connect(self._pick_input_file)
        self.btn_pick_dir = QPushButton()
        self.btn_pick_dir.clicked.connect(self._pick_input_dir)
        in_row.addWidget(self.lbl_input)
        in_row.addWidget(self.edit_input, 1)
        in_row.addWidget(self.btn_pick_file)
        in_row.addWidget(self.btn_pick_dir)
        io_layout.addLayout(in_row)

        out_row = QHBoxLayout()
        self.lbl_output = QLabel()
        self.lbl_output.setFixedWidth(74)
        self.edit_output = QLineEdit()
        self.edit_output.textChanged.connect(self._on_input_changed)
        self.btn_pick_out = QPushButton()
        self.btn_pick_out.clicked.connect(self._pick_output)
        self.chk_in_place = QCheckBox()
        self.chk_in_place.toggled.connect(self._sync_mode_controls)
        out_row.addWidget(self.lbl_output)
        out_row.addWidget(self.edit_output, 1)
        out_row.addWidget(self.btn_pick_out)
        self.chk_auto_rename = QCheckBox()
        self.chk_auto_rename.setChecked(True)
        self.chk_auto_rename.toggled.connect(self._update_cmd_preview)
        out_row.addWidget(self.chk_auto_rename)
        out_row.addWidget(self.chk_in_place)
        io_layout.addLayout(out_row)

        main.addWidget(self.grp_io)

        # Options Tabs (keeps interface clean while exposing 100% of CLI options)
        self.tabs = QTabWidget()

        # Tab 1: Basic Mode & Acceleration
        tab_basic = QWidget()
        basic_grid = QGridLayout(tab_basic)
        basic_grid.setContentsMargins(10, 10, 10, 10)
        basic_grid.setHorizontalSpacing(18)
        basic_grid.setVerticalSpacing(10)

        self.mode_group = QButtonGroup(self)
        self.rb_auto = QRadioButton()
        self.rb_snr = QRadioButton()
        self.rb_bitrate = QRadioButton()
        self.rb_auto.setChecked(True)
        for rb in (self.rb_auto, self.rb_snr, self.rb_bitrate):
            self.mode_group.addButton(rb)
            rb.toggled.connect(self._sync_mode_controls)

        self.cmb_auto = QComboBox()
        self.cmb_auto.addItem("compact (45 dB)", "compact")
        self.cmb_auto.addItem("balanced (55 dB)", "balanced")
        self.cmb_auto.addItem("quality (65 dB)", "quality")
        self.cmb_auto.setCurrentIndex(1)
        self.cmb_auto.currentIndexChanged.connect(self._update_cmd_preview)

        self.spn_snr = QDoubleSpinBox()
        self.spn_snr.setRange(0.01, 200.0)
        self.spn_snr.setDecimals(2)
        self.spn_snr.setSingleStep(1.0)
        self.spn_snr.setValue(55.0)
        self.spn_snr.setSuffix(" dB")
        self.spn_snr.valueChanged.connect(self._update_cmd_preview)

        self.spn_bitrate = QDoubleSpinBox()
        self.spn_bitrate.setRange(0.01, 10000.0)
        self.spn_bitrate.setDecimals(2)
        self.spn_bitrate.setSingleStep(10.0)
        self.spn_bitrate.setValue(440.0)
        self.spn_bitrate.setSuffix(" kbps")
        self.spn_bitrate.valueChanged.connect(self._update_cmd_preview)

        self.chk_max_br = QCheckBox()
        self.chk_max_br.toggled.connect(self._sync_mode_controls)
        self.spn_max_br = QDoubleSpinBox()
        self.spn_max_br.setRange(0.01, 10000.0)
        self.spn_max_br.setDecimals(2)
        self.spn_max_br.setSingleStep(10.0)
        self.spn_max_br.setValue(520.0)
        self.spn_max_br.setSuffix(" kbps")
        self.spn_max_br.valueChanged.connect(self._update_cmd_preview)

        basic_grid.addWidget(self.rb_auto, 0, 0)
        basic_grid.addWidget(self.cmb_auto, 0, 1)
        basic_grid.addWidget(self.rb_snr, 1, 0)
        basic_grid.addWidget(self.spn_snr, 1, 1)
        basic_grid.addWidget(self.rb_bitrate, 2, 0)
        basic_grid.addWidget(self.spn_bitrate, 2, 1)
        basic_grid.addWidget(self.chk_max_br, 3, 0)
        basic_grid.addWidget(self.spn_max_br, 3, 1)

        self.hint = QLabel()
        self.hint.setObjectName("hint")
        basic_grid.addWidget(self.hint, 4, 0, 1, 4)
        # Right side of Tab 1: Acceleration backend
        self.lbl_backend = QLabel()
        self.cmb_backend = QComboBox()
        for val in (("cpu",) if PORTABLE else ("auto", "vulkan", "opencl", "cpu")):
            self.cmb_backend.addItem("Auto (Vulkan / CPU)" if val == "auto" else val, val)
        self.cmb_backend.currentIndexChanged.connect(self._sync_mode_controls)

        self.lbl_device = QLabel()
        self.spn_device = QSpinBox()
        self.spn_device.setRange(0, 15)
        self.spn_device.valueChanged.connect(self._update_cmd_preview)

        self.lbl_workers = QLabel()
        self.spn_workers = QSpinBox()
        self.spn_workers.setRange(1, 16)
        self.spn_workers.setValue(8)
        self.spn_workers.valueChanged.connect(self._update_cmd_preview)

        self.chk_gpu_refine = QCheckBox()
        self.chk_gpu_refine.setChecked(True)
        self.chk_gpu_refine.toggled.connect(self._sync_mode_controls)

        basic_grid.addWidget(self.lbl_backend, 0, 2)
        basic_grid.addWidget(self.cmb_backend, 0, 3)
        basic_grid.addWidget(self.lbl_device, 1, 2)
        basic_grid.addWidget(self.spn_device, 1, 3)
        basic_grid.addWidget(self.lbl_workers, 2, 2)
        basic_grid.addWidget(self.spn_workers, 2, 3)
        basic_grid.addWidget(self.chk_gpu_refine, 3, 2, 1, 2)
        self.chk_gap_retry = QCheckBox()
        self.chk_gap_retry.setChecked(True)
        self.chk_gap_retry.toggled.connect(self._update_cmd_preview)
        basic_grid.addWidget(self.chk_gap_retry, 4, 2, 1, 2)
        basic_grid.setColumnStretch(1, 1)
        basic_grid.setColumnStretch(3, 1)

        # Tab 2: Batch, Safety & Metadata
        tab_adv = QWidget()
        adv_grid = QGridLayout(tab_adv)
        adv_grid.setContentsMargins(10, 10, 10, 10)
        adv_grid.setHorizontalSpacing(18)
        adv_grid.setVerticalSpacing(8)

        self.chk_recursive = QCheckBox()
        self.lbl_jobs = QLabel()
        self.spn_jobs = QSpinBox()
        self.spn_jobs.setRange(1, 32)
        self.spn_jobs.setValue(1)
        self.chk_skip_existing = QCheckBox()
        self.chk_keep_smaller = QCheckBox()
        self.chk_verify = QCheckBox()
        self.chk_verify.setChecked(True)
        self.chk_dry_run = QCheckBox()
        self.chk_force = QCheckBox()
        self.chk_force.toggled.connect(self._sync_mode_controls)
        self.chk_skip_existing.toggled.connect(self._sync_mode_controls)
        self.chk_no_metadata = QCheckBox()
        self.chk_no_encoder_tag = QCheckBox()

        for w in (
            self.chk_recursive, self.chk_skip_existing, self.chk_keep_smaller,
            self.chk_verify, self.chk_dry_run, self.chk_force,
            self.chk_no_metadata, self.chk_no_encoder_tag,
        ):
            w.toggled.connect(self._update_cmd_preview)
        self.spn_jobs.valueChanged.connect(self._update_cmd_preview)

        jobs_row = QHBoxLayout()
        jobs_row.addWidget(self.lbl_jobs)
        jobs_row.addWidget(self.spn_jobs)
        jobs_row.addStretch()

        adv_grid.addWidget(self.chk_recursive, 0, 0)
        adv_grid.addLayout(jobs_row, 0, 1)
        adv_grid.addWidget(self.chk_skip_existing, 1, 0)
        adv_grid.addWidget(self.chk_keep_smaller, 1, 1)
        adv_grid.addWidget(self.chk_verify, 2, 0)
        adv_grid.addWidget(self.chk_dry_run, 2, 1)
        adv_grid.addWidget(self.chk_force, 3, 0)
        adv_grid.addWidget(self.chk_no_metadata, 3, 1)
        adv_grid.addWidget(self.chk_no_encoder_tag, 4, 0)

        # Tab 3: CLI Output & Scripting Flags
        tab_cli = QWidget()
        cli_layout = QVBoxLayout(tab_cli)
        cli_layout.setContentsMargins(10, 10, 10, 10)
        cli_layout.setSpacing(8)

        cli_flags = QGridLayout()
        self.chk_json = QCheckBox()
        self.chk_json.setChecked(True)
        self.chk_trace = QCheckBox()
        self.chk_quiet = QCheckBox()
        self.chk_no_progress = QCheckBox()
        for w in (self.chk_json, self.chk_trace, self.chk_quiet, self.chk_no_progress):
            w.toggled.connect(self._update_cmd_preview)
        cli_flags.addWidget(self.chk_json, 0, 0)
        cli_flags.addWidget(self.chk_trace, 0, 1)
        cli_flags.addWidget(self.chk_quiet, 1, 0)
        cli_flags.addWidget(self.chk_no_progress, 1, 1)
        cli_layout.addLayout(cli_flags)

        self.txt_extra = QLineEdit()
        self.txt_extra.setPlaceholderText("Extra CLI args (optional)")
        self.txt_extra.textChanged.connect(self._update_cmd_preview)
        form_extra = QFormLayout()
        self.lbl_extra = QLabel()
        form_extra.addRow(self.lbl_extra, self.txt_extra)
        cli_layout.addLayout(form_extra)
        cli_layout.addStretch()

        self.tabs.addTab(tab_basic, "")
        self.tabs.addTab(tab_adv, "")
        self.tabs.addTab(tab_cli, "")
        main.addWidget(self.tabs)

        # Command preview bar
        cmd_row = QHBoxLayout()
        self.lbl_cmd = QLabel()
        self.edit_cmd = QLineEdit()
        self.edit_cmd.setReadOnly(True)
        mono = QFont("Consolas")
        mono.setStyleHint(QFont.StyleHint.Monospace)
        mono.setPointSize(9)
        self.edit_cmd.setFont(mono)
        self.btn_copy_cmd = QPushButton()
        self.btn_copy_cmd.clicked.connect(self._copy_cmd)
        cmd_row.addWidget(self.lbl_cmd)
        cmd_row.addWidget(self.edit_cmd, 1)
        cmd_row.addWidget(self.btn_copy_cmd)
        main.addLayout(cmd_row)

        # Action bar
        act_row = QHBoxLayout()
        self.btn_start = QPushButton()
        self.btn_start.setObjectName("primaryBtn")
        self.btn_start.clicked.connect(self._start_encode)
        self.btn_cancel = QPushButton()
        self.btn_cancel.setObjectName("dangerBtn")
        self.btn_cancel.setEnabled(False)
        self.btn_cancel.clicked.connect(self._cancel_encode)
        self.btn_open_out = QPushButton()
        self.btn_open_out.clicked.connect(self._open_output_dir)
        self.progress = QProgressBar()
        self.progress.setRange(0, 100)
        self.progress.setTextVisible(False)
        self.progress.setValue(0)
        act_row.addWidget(self.btn_start)
        act_row.addWidget(self.btn_cancel)
        act_row.addWidget(self.btn_open_out)
        act_row.addWidget(self.progress, 1)
        main.addLayout(act_row)

        # Results & Log Tabs
        self.out_tabs = QTabWidget()
        self.table = QTableWidget(0, 8)
        self.table.setSelectionBehavior(QTableWidget.SelectionBehavior.SelectRows)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        self.table.horizontalHeader().setSectionResizeMode(1, QHeaderView.ResizeMode.Stretch)
        self.table.verticalHeader().hide()
        self.table.setAlternatingRowColors(True)
        for col,width in enumerate([92,180,96,82,120,76,70,140]):
            self.table.setColumnWidth(col,width)
        self.table.itemDoubleClicked.connect(self._show_row_detail)

        self.txt_log = QPlainTextEdit()
        self.txt_log.setReadOnly(True)
        self.txt_log.setMaximumBlockCount(2000)
        self.txt_log.setFont(mono)

        self.out_tabs.addTab(self.table, "")
        self.out_tabs.addTab(self.txt_log, "")
        main.addWidget(self.out_tabs, 1)

        # Status summary
        self.lbl_status = QLabel()
        self.lbl_status.setWordWrap(True)
        self.lbl_status.setTextFormat(Qt.TextFormat.PlainText)
        self.lbl_status.setStyleSheet("color: #344a5e; font-size: 12px;")
        main.addWidget(self.lbl_status)

    def _apply_lang(self) -> None:
        self.setWindowTitle(f"FlatFLAC {VERSION}")
        self.lbl_title.setText(f"FlatFLAC {VERSION}")
        self.lbl_subtitle.setText(
            self._tr(
                "拖入文件或文件夹，生成标准 FLAC。编码可能改变原始音频，请保留原件。",
                "Drop a file or folder to encode. Lossy processing can change the audio. Keep the original.",
            )
        )
        self._update_hint()
        for i, label in enumerate([self._tr("紧凑","Compact"),self._tr("均衡","Balanced"),self._tr("高保真","Quality")]):
            self.cmb_auto.setItemText(i, f"{label}   ·   {45+10*i} dB")
        self.btn_lang.setText("EN" if self.lang == "zh" else "中文")

        self.grp_io.setTitle(self._tr("输入与输出", "Input & Output"))
        self.lbl_input.setText(self._tr("输入路径", "Input"))
        self.edit_input.setPlaceholderText(self._tr("拖入音频文件或文件夹，或点击右侧选择", "Drop audio file/folder here or browse"))
        self.btn_pick_file.setText(self._tr("选择文件", "File…"))
        self.btn_pick_dir.setText(self._tr("选择文件夹", "Folder…"))
        self.lbl_output.setText(self._tr("输出路径", "Output"))
        self.chk_auto_rename.setText(self._tr("重名时编号", "Auto-rename"))
        self.chk_auto_rename.setToolTip(self._tr("保留已有文件，新文件依次加 (1)、(2)。跳过、强制覆盖或原地替换优先。", "Keep existing files and add (1), (2), etc. Skip, force and in-place take priority."))
        self._on_input_changed()
        self.btn_pick_out.setText(self._tr("浏览…", "Browse…"))
        self.chk_in_place.setText(self._tr("原地替换", "In-place"))

        self.tabs.setTabText(0, self._tr("编码设置", "Quality & Backend"))
        self.tabs.setTabText(1, self._tr("批处理 / 校验 / 元数据", "Batch / Verify / Metadata"))
        self.tabs.setTabText(2, self._tr("命令行选项", "CLI Flags"))

        self.rb_auto.setText(self._tr("自动预设", "Auto Preset"))
        self.rb_snr.setText(self._tr("整曲 SNR 下限", "Whole-track SNR"))
        self.rb_bitrate.setText(self._tr("平均码率上限", "Average rate limit"))
        self.chk_max_br.setText(self._tr("同时限制码率", "Max Bitrate"))

        self.lbl_backend.setText(self._tr("加速后端", "Backend"))
        self.lbl_device.setText(self._tr("GPU 编号", "GPU Index"))
        self.lbl_workers.setText(self._tr("CPU 探测线程", "CPU Workers"))
        self.chk_gap_retry.setText(self._tr("定码率补搜", "Fixed-rate retry"))
        self.chk_gap_retry.setToolTip(self._tr("CPU 与精修 GPU 补测较细量化档。", "Probe finer scales on CPU or refined GPU."))
        self.chk_gpu_refine.setText(self._tr("GPU 边界精修", "GPU boundary refinement"))

        self.chk_recursive.setText(self._tr("递归子目录", "Recursive"))
        self.lbl_jobs.setText(self._tr("并发文件数 (-j):", "Parallel jobs (-j):"))
        self.chk_skip_existing.setText(self._tr("跳过已存在输出", "Skip existing"))
        self.chk_keep_smaller.setText(self._tr("未变小时保留原文件", "Keep original if smaller"))
        self.chk_verify.setText(self._tr("写后 flac -t 校验", "Verify with flac -t"))
        self.chk_dry_run.setText(self._tr("仅检查，不写文件", "Dry run"))
        self.chk_force.setText(self._tr("强制覆盖 / 忽略防二次压缩", "Force overwrite / guard bypass"))
        self.chk_no_metadata.setText(self._tr("不复制元数据与封面", "Strip metadata"))
        self.chk_no_encoder_tag.setText(self._tr("不写 ENCODER 标签", "No ENCODER tag"))

        self.chk_json.setText(self._tr("命令包含 --json（GUI 内部始终解析 JSON）", "Include --json in preview"))
        self.chk_trace.setText(self._tr("包含搜索轨迹", "Include probe trace"))
        self.chk_quiet.setText(self._tr("静默模式", "Quiet"))
        self.chk_no_progress.setText(self._tr("关闭终端进度", "No stderr progress"))
        self.lbl_extra.setText(self._tr("附加参数:", "Extra args:"))

        self.lbl_cmd.setText(self._tr("等效命令:", "CLI:"))
        self.btn_copy_cmd.setText(self._tr("复制", "Copy"))
        self.btn_start.setText(self._tr("开始编码", "Encode"))
        self.btn_cancel.setText(self._tr("停止", "Stop"))
        self.btn_open_out.setText(self._tr("打开输出目录", "Open Output"))

        self.out_tabs.setTabText(0, self._tr("处理结果", "Results"))
        self.out_tabs.setTabText(1, self._tr("日志输出", "Log"))
        self.table.setHorizontalHeaderLabels([
            self._tr("状态", "Status"),
            self._tr("文件", "File"),
            self._tr("码率 (kbps)", "kbps"),
            self._tr("SNR (dB)", "SNR"),
            self._tr("后端", "Backend"),
            self._tr("耗时 (s)", "Time"),
            self._tr("速度", "Speed"),
            self._tr("说明", "Note"),
        ])
        if not self.worker and not self.results:
            self.lbl_status.setText(self._tr("就绪。", "Ready."))

    def _toggle_lang(self) -> None:
        self.lang = "en" if self.lang == "zh" else "zh"
        self.settings.setValue("lang", self.lang)
        self._apply_lang()
        for i, rec in enumerate(self.results):
            status = "capped" if rec.get("capped_by_max_bitrate") else rec["status"]
            label = {"ok":"完成","skipped_existing":"已跳过","error":"失败","capped":"已限码率","dry_run":"已检查"}.get(status,status)
            self.table.item(i, 0).setText(self._tr(label, status))

    def _on_input_changed(self) -> None:
        if not self.edit_output.text().strip():
            self.edit_output.setPlaceholderText(self._effective_output() or str(music_directory()))
        self._update_cmd_preview()

    def _rename_active(self):
        return self.chk_auto_rename.isChecked() and not (
            self.chk_in_place.isChecked() or self.chk_force.isChecked() or self.chk_skip_existing.isChecked()
        )

    def _sync_mode_controls(self) -> None:
        self.cmb_auto.setEnabled(self.rb_auto.isChecked())
        self.spn_snr.setEnabled(self.rb_snr.isChecked())
        self.spn_bitrate.setEnabled(self.rb_bitrate.isChecked())

        allow_cap = not self.rb_bitrate.isChecked()
        self.chk_max_br.setEnabled(allow_cap)
        self.spn_max_br.setEnabled(allow_cap and self.chk_max_br.isChecked())

        in_place = self.chk_in_place.isChecked()
        self.edit_output.setEnabled(not in_place)
        self.btn_pick_out.setEnabled(not in_place)
        self.chk_auto_rename.setEnabled(not (in_place or self.chk_force.isChecked() or self.chk_skip_existing.isChecked()))

        backend = self.cmb_backend.currentData()
        gpu_possible = backend in ("auto", "vulkan", "opencl")
        self.spn_device.setEnabled(gpu_possible)
        self.chk_gpu_refine.setEnabled(gpu_possible)
        self.chk_gap_retry.setEnabled(self.rb_bitrate.isChecked() and (not gpu_possible or backend == "auto" or self.chk_gpu_refine.isChecked()))

        self._update_hint()
        self._on_input_changed()

    def _update_hint(self):
        if self.rb_bitrate.isChecked():
            t = self._tr("按完整文件计算平均码率上限，单帧码率可变。", "The average rate applies to the file. Individual frames may vary.")
        elif self.chk_max_br.isChecked():
            t = self._tr("优先满足码率上限，整曲 SNR 可能低于目标。", "The rate cap takes priority. Whole-track SNR may fall below the target.")
        else:
            t = self._tr("整曲 SNR 按全曲信号与误差的总能量计算，包含静音和尾音。", "Whole-track SNR uses total signal and error energy, including silence and fades.")
        self.hint.setText(t)

    def _effective_output(self) -> str:
        if self.chk_in_place.isChecked():
            return ""
        out = self.edit_output.text().strip().strip('"')
        inp = self.edit_input.text().strip().strip('"')
        if not inp:
            return ""
        p = Path(inp)
        if not p.name:
            return ""
        if out:
            if p.is_file() and Path(out).is_dir():
                return str(Path(out) / (p.stem + ".flac"))
            return out
        music = music_directory()
        if p.is_dir():
            dest = music / p.name
            if dest.resolve() == p.resolve():
                dest = music / (p.name + "_flatflac")
            return str(dest)
        return str(music / (p.stem + ".flac"))

    def _build_cli_args(self, *, for_preview: bool = False) -> list[str]:
        args: list[str] = []
        inp = self.edit_input.text().strip().strip('"')
        if inp or for_preview:
            args.append(inp if inp else "<input>")

        if self.chk_in_place.isChecked():
            args.append("--in-place")
        else:
            out = self._effective_output()
            if out or for_preview:
                args.extend(["-o", out if out else "<output.flac>"])

        if self.rb_auto.isChecked():
            args.extend(["--auto", self.cmb_auto.currentData()])
        elif self.rb_snr.isChecked():
            args.extend(["--snr", f"{self.spn_snr.value():g}"])
        else:
            args.extend(["--bitrate", f"{self.spn_bitrate.value():g}"])

        if not self.rb_bitrate.isChecked() and self.chk_max_br.isChecked():
            args.extend(["--max-bitrate", f"{self.spn_max_br.value():g}"])

        if self.chk_recursive.isChecked():
            args.append("-r")
        if self.spn_jobs.value() > 1:
            args.extend(["-j", str(self.spn_jobs.value())])
        if self._rename_active():
            args.append("--auto-rename")
        if self.chk_skip_existing.isChecked():
            args.append("--skip-existing")
        if self.chk_keep_smaller.isChecked():
            args.append("--keep-smaller")

        if not self.chk_verify.isChecked():
            args.append("--no-verify")
        if self.chk_dry_run.isChecked():
            args.append("--dry-run")
        if self.chk_force.isChecked():
            args.append("--force")

        if self.chk_no_metadata.isChecked():
            args.append("--no-metadata")
        if self.chk_no_encoder_tag.isChecked():
            args.append("--no-encoder-tag")

        backend = self.cmb_backend.currentData()
        if self.rb_bitrate.isChecked() and not self.chk_gap_retry.isChecked():
            args.append("--no-gap-retry")
        if backend != "auto":
            args.extend(["--backend", backend])
        if backend in ("auto", "vulkan", "opencl") and self.spn_device.value() != 0:
            args.extend(["--device", str(self.spn_device.value())])
        if backend in ("auto", "vulkan", "opencl") and not self.chk_gpu_refine.isChecked():
            args.append("--no-gpu-refine")
        if self.spn_workers.value() != 8:
            args.extend(["--workers", str(self.spn_workers.value())])

        if for_preview:
            if self.chk_json.isChecked():
                args.append("--json")
        else:
            args.append("--json")
        if self.chk_trace.isChecked():
            args.append("--trace")
        if self.chk_quiet.isChecked():
            args.append("-q")
        if self.chk_no_progress.isChecked():
            args.append("--no-progress")

        extra = self.txt_extra.text().strip()
        if extra:
            try:
                args.extend(shlex.split(extra, posix=(os.name != "nt")))
            except Exception:
                args.extend(extra.split())
        return args

    def _update_cmd_preview(self) -> None:
        parts = ["flatflac", *self._build_cli_args(for_preview=True)]
        if os.name == "nt":
            text = subprocess.list2cmdline(parts)
        else:
            text = " ".join(shlex.quote(p) for p in parts)
        self.edit_cmd.setText(text)

    def _copy_cmd(self) -> None:
        QApplication.clipboard().setText(self.edit_cmd.text())
        self.lbl_status.setText(self._tr("已复制 CLI 命令到剪贴板。", "Copied CLI command to clipboard."))

    def _pick_input_file(self) -> None:
        start_dir = self.settings.value("last_dir", str(Path.home()))
        path, _ = QFileDialog.getOpenFileName(
            self,
            self._tr("选择音频文件", "Select Audio File"),
            start_dir,
            "Audio (*.flac *.wav *.wave *.aif *.aiff *.aifc);;All Files (*)",
        )
        if path:
            self.edit_input.setText(path)
            self.settings.setValue("last_dir", str(Path(path).parent))

    def _pick_input_dir(self) -> None:
        start_dir = self.settings.value("last_dir", str(Path.home()))
        path = QFileDialog.getExistingDirectory(self, self._tr("选择音频文件夹", "Select Audio Folder"), start_dir)
        if path:
            self.edit_input.setText(path)
            self.settings.setValue("last_dir", path)

    def _pick_output(self) -> None:
        inp = self.edit_input.text().strip().strip('"')
        if inp and Path(inp).is_dir():
            path = QFileDialog.getExistingDirectory(self, self._tr("选择输出文件夹", "Select Output Folder"), str(music_directory()))
            if path:
                self.edit_output.setText(path)
        else:
            start_dir = self._effective_output() or str(music_directory())
            path, _ = QFileDialog.getSaveFileName(
                self,
                self._tr("保存输出 FLAC", "Save Output FLAC"),
                start_dir,
                "FLAC Audio (*.flac)",
            )
            if path:
                if not path.lower().endswith(".flac"):
                    path += ".flac"
                self.edit_output.setText(path)

    def dragEnterEvent(self, event: QDragEnterEvent) -> None:
        if not self.worker and event.mimeData().hasUrls():
            event.acceptProposedAction()

    def dropEvent(self, event: QDropEvent) -> None:
        urls = event.mimeData().urls()
        if self.worker or not urls:
            return
        local = urls[0].toLocalFile()
        if local:
            self.edit_input.setText(local)
            self.lbl_status.setText(self._tr(f"已加载：{local}", f"Loaded: {local}"))

    def _save_settings(self) -> None:
        s = self.settings
        s.setValue("mode", "auto" if self.rb_auto.isChecked() else ("snr" if self.rb_snr.isChecked() else "bitrate"))
        s.setValue("auto_preset", self.cmb_auto.currentData())
        s.setValue("snr", self.spn_snr.value())
        s.setValue("bitrate", self.spn_bitrate.value())
        s.setValue("max_br_on", self.chk_max_br.isChecked())
        s.setValue("max_br", self.spn_max_br.value())
        s.setValue("backend", self.cmb_backend.currentData())
        s.setValue("device", self.spn_device.value())
        s.setValue("workers", self.spn_workers.value())
        s.setValue("gap_retry", self.chk_gap_retry.isChecked())
        s.setValue("gpu_refine", self.chk_gpu_refine.isChecked())
        s.setValue("recursive", self.chk_recursive.isChecked())
        s.setValue("jobs", self.spn_jobs.value())
        s.setValue("auto_rename", self.chk_auto_rename.isChecked())
        s.setValue("skip_existing", self.chk_skip_existing.isChecked())
        s.setValue("keep_smaller", self.chk_keep_smaller.isChecked())
        s.setValue("verify", self.chk_verify.isChecked())
        s.setValue("no_metadata", self.chk_no_metadata.isChecked())
        s.setValue("no_encoder_tag", self.chk_no_encoder_tag.isChecked())

    def _load_settings(self) -> None:
        s = self.settings
        mode = s.value("mode", "auto")
        if mode == "snr":
            self.rb_snr.setChecked(True)
        elif mode == "bitrate":
            self.rb_bitrate.setChecked(True)
        else:
            self.rb_auto.setChecked(True)
        idx = self.cmb_auto.findData(s.value("auto_preset", "balanced"))
        if idx >= 0:
            self.cmb_auto.setCurrentIndex(idx)
        self.spn_snr.setValue(float(s.value("snr", 55.0)))
        self.spn_bitrate.setValue(float(s.value("bitrate", 440.0)))
        self.chk_max_br.setChecked(str(s.value("max_br_on", "false")).lower() == "true")
        self.spn_max_br.setValue(float(s.value("max_br", 520.0)))
        bidx = self.cmb_backend.findData(s.value("backend", "auto"))
        if bidx >= 0:
            self.cmb_backend.setCurrentIndex(bidx)
        self.spn_device.setValue(int(s.value("device", 0)))
        self.spn_workers.setValue(int(s.value("workers", 8)))
        self.chk_gap_retry.setChecked(str(s.value("gap_retry", "true")).lower() == "true")
        self.chk_gpu_refine.setChecked(str(s.value("gpu_refine", "true")).lower() == "true")
        self.chk_recursive.setChecked(str(s.value("recursive", "false")).lower() == "true")
        self.spn_jobs.setValue(int(s.value("jobs", 1)))
        self.chk_auto_rename.setChecked(str(s.value("auto_rename", "true")).lower() == "true")
        self.chk_skip_existing.setChecked(str(s.value("skip_existing", "false")).lower() == "true")
        self.chk_keep_smaller.setChecked(str(s.value("keep_smaller", "false")).lower() == "true")
        self.chk_verify.setChecked(str(s.value("verify", "true")).lower() == "true")
        self.chk_no_metadata.setChecked(str(s.value("no_metadata", "false")).lower() == "true")
        self.chk_no_encoder_tag.setChecked(str(s.value("no_encoder_tag", "false")).lower() == "true")

    def _start_encode(self) -> None:
        inp = self.edit_input.text().strip().strip('"')
        if not inp or not Path(inp).exists():
            QMessageBox.warning(
                self,
                "FlatFLAC",
                self._tr("请先选择有效的输入音频文件或文件夹。", "Please select a valid input file or folder first."),
            )
            return

        if self.worker:
            return
        source = Path(inp)
        out = self._effective_output()
        inplace = self.chk_in_place.isChecked()
        if inplace and source.is_file() and source.suffix.lower() != ".flac":
            QMessageBox.warning(self, "FlatFLAC", self._tr("原地替换只支持 FLAC 文件。", "In-place encoding requires a FLAC file."))
            return
        if not inplace and ((source.is_file() and Path(out).suffix.lower() != ".flac") or (source.resolve() == Path(out).resolve() and not (source.is_file() and self._rename_active()))):
            QMessageBox.warning(self, "FlatFLAC", self._tr("请选择独立的输出目录或 .flac 文件。", "Choose a separate folder or a .flac output file."))
            return
        if not self.chk_dry_run.isChecked() and (inplace or self.chk_force.isChecked() or self.txt_extra.text().strip()):
            message = self._tr("原地替换、强制覆盖或附加参数可能改写现有文件。请核对命令并确认已有备份。", "In-place, force or extra options can replace existing files. Review the command and check your backup.")
            if QMessageBox.question(self, "FlatFLAC", message + "\n\n" + self.edit_cmd.text(),
                    QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No, QMessageBox.StandardButton.No) != QMessageBox.StandardButton.Yes:
                return
        self._last_path = out or inp
        self._save_settings()
        self.results.clear()
        self.table.setRowCount(0)
        self.txt_log.clear()
        self.progress.setRange(0, 0)  # indeterminate until records arrive
        self.grp_io.setEnabled(False)
        self.tabs.setEnabled(False)
        self.out_tabs.setCurrentIndex(0)
        self._started = time.monotonic()
        self._clock.start(500)
        self.btn_start.setEnabled(False)
        self.btn_cancel.setEnabled(True)
        self.lbl_status.setText(self._tr("正在处理…", "Processing…"))

        cli_args = self._build_cli_args(for_preview=False)
        self.txt_log.appendPlainText(f"> flatflac {subprocess.list2cmdline(cli_args)}")
        self.worker = EncodeWorker(cli_args, Path.cwd())
        self.worker.record_ready.connect(self._on_record)
        self.worker.log_line.connect(self.txt_log.appendPlainText)
        self.worker.finished_run.connect(self._on_finished)
        self.worker.finished.connect(self._release_worker)
        self.worker.start()

    def _release_worker(self):
        self.worker.deleteLater()
        self.worker = None
        self.btn_start.setEnabled(True)
        self.grp_io.setEnabled(True)
        self.tabs.setEnabled(True)
        if self._closing:
            self.close()

    def _cancel_encode(self) -> None:
        if self.worker:
            self._clock.stop()
            self.btn_cancel.setEnabled(False)
            self.lbl_status.setText(self._tr("正在停止…", "Stopping…"))
            self.worker.cancel()

    def _on_record(self, rec: dict) -> None:
        rec.setdefault("source", self.edit_input.text())
        rec.setdefault("status", "error" if "error" in rec else "ok")
        self.results.append(rec)
        row = self.table.rowCount()
        self.table.insertRow(row)

        status = rec.get("status", "error" if "error" in rec else "ok")
        src_name = Path(rec.get("source", "")).name or rec.get("source", "")
        kbps = f"{rec['kbps']:.2f}" if "kbps" in rec else "—"
        if rec.get("exact"):
            snr = self._tr("无损", "exact")
        elif rec.get("snr_db") is not None:
            snr = f"{rec['snr_db']:.2f}"
        else:
            snr = "—"
        backend = rec.get("backend", "—")
        if rec.get("gpu_refine"):
            backend += "+refine"
        sec = f"{rec['seconds']:.2f}" if "seconds" in rec else "—"
        rt = f"{rec['rt']:.1f}×" if "rt" in rec else "—"
        note = rec.get("error") or rec.get("recompression_warning") or rec.get("reason") or ""

        if rec.get("capped_by_max_bitrate"):
            note = self._tr("已触及码率上限，请核对 SNR", "Rate capped, check SNR")
            status = "capped"
        if status=="dry_run":
            note = f"{rec.get('bits','?')} bit · {rec.get('sample_rate',0)/1000:g} kHz · {rec.get('channels','?')} ch"
        label = {"ok":"完成","skipped_existing":"已跳过","error":"失败","capped":"已限码率","dry_run":"已检查"}.get(status,status)
        vals = [self._tr(label,status), src_name, kbps, snr, backend, sec, rt, note]
        for col, text in enumerate(vals):
            item = QTableWidgetItem(str(text))
            item.setToolTip(str(rec.get("source") if col == 1 else text))
            if col == 0:
                if status == "ok":
                    item.setForeground(QColor("#2457b5"))
                elif status == "error":
                    item.setForeground(QColor("#b42318"))
                else:
                    item.setForeground(QColor("#5a6d7e"))
            self.table.setItem(row, col, item)
        self.lbl_status.setText(
            self._tr(f"已完成 {len(self.results)} 项…", f"Completed {len(self.results)} item(s)…")
        )

    def _on_finished(self, rc: int, last_err: str) -> None:
        self._clock.stop()
        self.btn_cancel.setEnabled(False)
        self.progress.setRange(0, 100)
        self.progress.setValue(100 if rc == 0 else 0)

        ok_n = sum(r.get("status") == "ok" for r in self.results)
        skip_n = sum(r.get("status") == "skipped_existing" for r in self.results)
        dry_n = sum(r.get("status") == "dry_run" for r in self.results)
        cap_n = sum(bool(r.get("capped_by_max_bitrate")) for r in self.results)
        err_n = sum(1 for r in self.results if r.get("status") == "error" or "error" in r)

        if rc == -1:
            self.lbl_status.setText(self._tr("已取消。", "Cancelled."))
        elif rc == 0:
            summary = self._tr(f"已编码 {ok_n} 项  ·  仅检查 {dry_n} 项  ·  跳过 {skip_n} 项",f"Encoded {ok_n}  ·  Inspected {dry_n}  ·  Skipped {skip_n}")
            if cap_n:
                summary += self._tr(f"  ·  {cap_n} 项受码率限制，请核对 SNR",f"  ·  {cap_n} capped, check SNR")
            self.lbl_status.setText(summary)
        else:
            msg = self._tr(
                f"结束（退出码 {rc}）：成功 {ok_n} 项，失败 {err_n} 项。{last_err}",
                f"Finished (exit {rc}): {ok_n} ok, {err_n} failed. {last_err}",
            )
            self.lbl_status.setText(msg)
            if err_n == 0 and last_err:
                self.out_tabs.setCurrentIndex(1)

    def _show_row_detail(self, item: QTableWidgetItem) -> None:
        idx = item.row()
        if 0 <= idx < len(self.results):
            QMessageBox.information(
                self,
                self._tr("详情 (JSON)", "Details (JSON)"),
                json.dumps(self.results[idx], indent=2, ensure_ascii=False),
            )

    def _open_output_dir(self) -> None:
        target = self._last_path or self._effective_output() or self.edit_input.text().strip().strip('"')
        if not target:
            return
        p = Path(target)
        folder = p if p.is_dir() else p.parent
        if not folder.exists():
            return
        if os.name == "nt":
            os.startfile(str(folder))
        elif sys.platform == "darwin":
            subprocess.Popen(["open", str(folder)])
        else:
            subprocess.Popen(["xdg-open", str(folder)])

    def closeEvent(self, event) -> None:
        self._save_settings()
        if self.worker:
            event.ignore()
            if not self._closing and QMessageBox.question(self, "FlatFLAC",
                self._tr("停止当前任务并退出？已写入的文件将保留。","Stop encoding and exit? Finished files will remain."),
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No, QMessageBox.StandardButton.No) == QMessageBox.StandardButton.Yes:
                self._closing = True
                self._cancel_encode()
            return
        super().closeEvent(event)


def main() -> int:
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    app.setApplicationName("FlatFLAC")
    win = FlatFLACWindow()
    if len(sys.argv) > 1 and Path(sys.argv[1]).exists():
        win.edit_input.setText(str(Path(sys.argv[1]).resolve()))
    win.show()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
