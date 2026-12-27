# FlatFLAC 1.4.0 GUI

FlatFLAC 1.4.0 pairs a minimalist dark-obsidian cross-platform GUI (`flatflac_gui.py`) with the zero-Python native C11 `flatflac` engine. **Processing is lossy. Keep your originals.**

## Installation

- **Windows x64 (Standalone)** — Extract `flatflac-1.4.0-win64-standalone.zip` anywhere and open `FlatFLAC-GUI.exe` (includes bundled Python + trimmed PyQt6, `flatflac.exe`, `libFLAC.dll`, and the new FlatFLAC icon; zero external runtime required).
- **Debian / Ubuntu (Desktop)** — `sudo apt install ./flatflac-desktop_1.4.0-1_amd64.deb`, then launch **FlatFLAC** from the applications menu or run `flatflac-gui`.
- **Linux x86_64** — Extract `flatflac-1.4.0-linux-amd64.tar.gz` (requires `python3-pyqt6`) and run `./flatflac-gui`.

## High-DPI controls

Type a number or use the separate −/+ buttons. Auto shows the default device in a read-only selector. Select GPU to choose Vulkan or OpenCL and a device by name. Switching APIs preserves the selection if that name is still present. The preview starts at the executable name. Copy CLI includes the full executable path.

Skip existing and Force are mutually exclusive. Force permits overwriting the output and bypasses the recompression guard. In-place separately controls replacement of the source.

## Usage

- Double-click a row to open the source folder. Explorer selects the original file even when the proposed output was renamed. Open output navigates to the destination.
- Compare actual file sizes in the Before → After column and the batch total. Hover over the sizes for exact bytes. The bitrate tooltip shows the separate audio budget, headroom and any overrun before the last correction.

- Add individual files or import a folder. Subfolder import applies when you add the folder. Check rows to remove them from the queue only. All remaining files are encoded, including unchecked rows.
- The default destination is `flatflac_output` beside individual inputs or inside an imported folder, preserving relative directories. Reset returns to this default and clears In-place. With a custom destination, imported folders keep their top-level name.
- The default conflict policy proposes `name (1).flac`, `name (2).flac` and so on. Review all conflicts in one dialog before starting. Cancel leaves the queue and files intact. Explicit Skip existing, Force and In-place override the normal file policy. Two active jobs cannot share an output.
- Parallel tracks defaults to two when possible. Total threads is the CPU worker budget across the queue. Eight threads and two tracks means four workers for each track. I/O, GUI and driver threads are separate. The command preview describes the first file. Stop cancels active encoders and prevents new launches.
- Custom SNR starts at 30.79 dB, a reference from uniform quantization at a step of 10% of local RMS. It is an estimate, not a universal attainable minimum. The whole-track SNR is a floor unless an explicit bitrate cap takes priority. Enable Verify to see the decoded SNR.

- **Encode Tab**: Drop one or more FLAC / WAV / AIFF files or folders onto the window. Pick a quality preset (`50 / 55 / 60 dB`, custom SNR, or target bitrate), choose hardware (`Auto`, `CPU (AVX2)`, or `GPU` with `Vulkan` / `OpenCL` and auto-detected GPU device), optionally enable **`Compat (2048)`** (`--compat`, fixed 2048 blocksize for legacy hardware players) and **`Verify`** (`--verify`), and click **Start Encoding**. Click **Advanced** to reveal bitrate ceiling (`--max-bitrate`), parallel tracks and the shared CPU worker budget, metadata/guard flags, and live CLI command copy.
- **Analyze Tab**: Drop an encoded file and its lossless reference to run the native AVX2+FMA3 auditor (`flatflac --analyze`), displaying whole-track SNR, weak-passage P01/P10, SegSNR, bitrate savings, clip/$T_{ijh}$/MD5 compliance, and audit latency in milliseconds.

---

**中文说明**　双击队列项打开源文件夹。压缩前后体积包含元数据，悬停可查看精确字节数。自动模式锁定设备选择，切换至显卡模式可手动选卡。Windows 用户直接解压 `flatflac-1.4.0-win64-standalone.zip` 并双击 `FlatFLAC-GUI.exe`（已内置全部运行环境，无需预装 Python/Qt）；Debian/Ubuntu 用户运行 `sudo apt install ./flatflac-desktop_1.4.0-1_amd64.deb` 后从应用菜单启动。支持多文件/文件夹拖拽、主控条一键切换 **CPU / 显卡 (Vulkan / OpenCL)** 与 **兼容模式 (固定 2048 块)**、折叠高级参数抽屉，以及独立的 **AVX2 极速质检页**。有损处理请保留原件。
