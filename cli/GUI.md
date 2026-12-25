# FlatFLAC 1.3.0 GUI

FlatFLAC 1.3.0 pairs a minimalist dark-obsidian cross-platform GUI (`flatflac_gui.py`) with the zero-Python native C11 `flatflac` engine. **Processing is lossy. Keep your originals.**

## Installation

- **Windows x64 (Standalone)** — Extract `flatflac-1.3.0-win64-standalone.zip` anywhere and open `FlatFLAC-GUI.exe` (includes bundled Python 3.12 + trimmed PyQt6, `flatflac.exe`, `libFLAC.dll`, and the new FlatFLAC icon; zero external runtime required).
- **Debian / Ubuntu (Desktop)** — `sudo apt install ./flatflac-desktop_1.3.0-1_amd64.deb`, then launch **FlatFLAC** from the applications menu or run `flatflac-gui`.
- **Generic Linux / macOS** — Extract `flatflac-1.3.0-linux-amd64.tar.gz` (requires `python3-pyqt6`) and run `./flatflac-gui`.

## Usage

- **Encode Tab**: Drop one or more FLAC / WAV / AIFF files or folders onto the window. Pick a quality preset (`50 / 55 / 60 dB`, custom SNR, or target bitrate), choose hardware (`Auto`, `CPU (AVX2)`, or `GPU` with `Vulkan` / `OpenCL` and auto-detected GPU device), optionally enable **`Compat (2048)`** (`--compat`, fixed 2048 blocksize for legacy hardware players) and **`Verify`** (`--verify`), and click **Start Encoding**. Click **Advanced** to reveal bitrate ceiling (`--max-bitrate`), batch concurrency (`-j`), CPU threads (`-w`), metadata/guard flags, and live CLI command copy.
- **Analyze Tab**: Drop an encoded file and its lossless reference to run the native 8-thread AVX2+FMA3 auditor (`flatflac --analyze`), displaying whole-track SNR, weak-passage P01/P10, SegSNR, bitrate savings, clip/$T_{ijh}$/MD5 compliance, and audit latency in milliseconds.

---

**中文说明**：Windows 用户直接解压 `flatflac-1.3.0-win64-standalone.zip` 并双击 `FlatFLAC-GUI.exe`（已内置全部运行环境，无需预装 Python/Qt）；Debian/Ubuntu 用户运行 `sudo apt install ./flatflac-desktop_1.3.0-1_amd64.deb` 后从应用菜单启动。支持多文件/文件夹拖拽、主控条一键切换 **CPU / 显卡 (Vulkan / OpenCL)** 与 **兼容模式 (固定 2048 块)**、折叠高级参数抽屉，以及独立的 **AVX2 极速质检页**。有损处理请保留原件。
