"""Windowless launcher for FlatFLAC PyQt6 GUI (double-click on Windows with pythonw.exe)."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from cli.flatflac_gui import main

if __name__ == "__main__":
    raise SystemExit(main())
