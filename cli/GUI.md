# FlatFLAC 1.1.2GUI

The bundled CLI is version 1.1.2. Input rates are 44.1, 48 and 96 kHz. Encoding is lossy.

Windows x64: extract the entire ZIP, then open FlatFLAC-GUI.exe. The runtime is included.
Debian 12 amd64: install the local file with sudo apt install ./flatflac_1.1.2-1+gui1_amd64.deb
Launch FlatFLAC from the desktop menu or run flatflac-gui. The flatflac CLI remains available.
This build upgrades the existing flatflac package. Keep your original audio.

Drag a file or directory into the window. The default output is a new .flatflac.flac file or a sibling _flatflac directory.
The three presets use 45, 55 and 65 dB whole-track targets. SNR uses both channels over the full duration.
An optional rate cap takes priority over SNR. Check capped rows. The bitrate mode limits average rate.
Double-click a result to inspect its JSON. Use the log for errors. Stopping leaves completed tracks intact.
For stdin and stdout audio pipes use the CLI. A supported GPU driver is optional.

Windows x64 请完整解压再双击 FlatFLAC-GUI.exe。Debian 安装后从应用菜单打开 FlatFLAC 或执行 flatflac-gui。
拖入文件或目录，输出留空会自动生成新路径。默认均衡档为整曲 55 dB。码率封顶优先于 SNR。
双击结果查看详情，批量处理前可用“仅检查”。有损处理请保留原件。已写出的文件不会随停止操作撤销。
