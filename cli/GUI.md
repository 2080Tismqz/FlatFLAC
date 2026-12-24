# FlatFLAC 1.2.0

**FlatFLAC 1.2.0** For encoding efficiency, the default is Vulkan with refinement (Vulkan-refine) for both single files and batches, falling back to CPU if Vulkan cannot initialize. For the paper baseline use --backend cpu --no-metadata --no-encoder-tag with the same source and bitrate. OpenCL remains available explicitly. Fixed-rate retry is on by default. Use --no-gap-retry or clear Fixed-rate retry in the GUI to disable extra fine-scale probes on CPU and refined GPU. This switch does not affect SNR mode. Saved GUI preferences are respected.

**1.2.0 refresh** CPU metering now defaults to 8 workers per track (range 1–16, `--workers`). Saved GUI choices are retained. When a capped SNR target is missed, the encoder can measure missing quantization steps and redistribute bytes. JSON `partial_snr_capped` means SNR improved but remains below target. Refined GPU encoding retries an over-budget selection with additional measured packets.

**1.2.0** When a bitrate cap prevents the first whole-track SNR allocation from meeting its target, FlatFLAC now searches the measured FLAC packets again. This applies to CPU, Vulkan and OpenCL with refinement. Run with --snr or --auto plus --max-bitrate. The JSON reason snr_recovered means that another allocation met the target without increasing the capped audio size. If no guarded solution is found, the bitrate ceiling still takes priority. Explicit bitrate mode, uncapped SNR and --no-gpu-refine keep their previous allocation paths.

The bundled CLI is version 1.2.0. Input rates are 44.1, 48 and 96 kHz. Encoding is lossy.

Windows x64: extract the entire ZIP, then open FlatFLAC-GUI.exe. The runtime is included.
Debian 12 amd64: install the local file with sudo apt install ./flatflac_1.2.0-4_amd64.deb
Launch FlatFLAC from the desktop menu or run flatflac-gui. The flatflac CLI remains available.
This build upgrades the existing flatflac package. Keep your original audio.

Drag a file or directory into the window. Leave Output blank to save to your Music folder using the original stem and .flac. A folder input keeps its relative tree under Music. When the default destination would be the input folder itself, a sibling with suffix _flatflac is used. Auto-rename adds (1), (2), etc. on conflicts. Skip existing, force and in-place take priority. The CLI opts in with --auto-rename.
The three presets use 45, 55 and 65 dB whole-track targets. SNR uses both channels over the full duration.
An optional rate cap takes priority over SNR. Check capped rows. The bitrate mode limits average rate.
Double-click a result to inspect its JSON. Use the log for errors. Stopping leaves completed tracks intact.
For stdin and stdout audio pipes use the CLI. A supported GPU driver is optional.

Windows x64 请完整解压再双击 FlatFLAC-GUI.exe。Debian 安装后从应用菜单打开 FlatFLAC 或执行 flatflac-gui。
拖入文件或目录，输出留空时默认保存到系统音乐目录，保留原名并使用 .flac。重名时自动编号，批量保留相对目录。默认均衡档为整曲 55 dB。码率封顶优先于 SNR。
双击结果查看详情，批量处理前可用“仅检查”。有损处理请保留原件。已写出的文件不会随停止操作撤销。
