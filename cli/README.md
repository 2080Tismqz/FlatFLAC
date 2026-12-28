# FlatFLAC 1.4.0 CLI and desktop app

[Download v1.4.0](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.0) · [Quick start](../README.md) · [简体中文](../README.zh-CN.md) · [日本語](../README.ja.md)

The current release uses the [native C11 encoder](../src/native/) and the [PyQt6 desktop client](flatflac_gui.py). Encoding changes the PCM samples. Keep the original recordings.

![Desktop queue](../docs/gui.png)

See the [desktop guide](GUI.md) for output naming, device selection and batch controls. The [CLI specification](../docs/CLI_SPEC_v1.4.md) covers the byte ceiling, whole-track SNR and verification. The Python encoder in this directory belongs to the legacy implementation.

- [Release history](../CHANGELOG.md)
- [Linux build](../src/native/build_linux.sh)
- [Windows and Linux packaging](../src/native/build_all.py)

---

## 简体中文说明

当前 `v1.4.0` 使用 [原生 C11 编码器](../src/native/) 与 [PyQt6 桌面端](flatflac_gui.py)。编码过程会修改 PCM 采样，**请务必保留原始无损文件**。

- 桌面端命名规则、设备选择与批量控制详见 [桌面 GUI 使用指南](GUI.zh-CN.md)
- 核心字节预算、整曲 SNR 与核验细节详见 [CLI 规格说明](../docs/CLI_SPEC_v1.4.zh-CN.md)
- 本目录下的 Python 编码器仅作早期历史实现保留
