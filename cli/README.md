# FlatFLAC 1.4.0 CLI and desktop app

[Download v1.4.0](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.0) · [Quick start](../README.md) · [简体中文](../README.zh-CN.md) · [日本語](../README.ja.md)

The current release uses the [native C11 encoder](../src/native/) and the [PyQt6 desktop client](flatflac_gui.py). Encoding changes the PCM samples. Keep the original recordings.

![Desktop queue](../docs/gui.png)

See the [desktop guide](GUI.md) for output naming, device selection and batch controls. The [CLI specification](../docs/CLI_SPEC_v1.4.md) covers the byte ceiling, whole-track SNR and verification. The Python encoder in this directory belongs to the legacy implementation.

- [Release history](../CHANGELOG.md)
- [Linux build](../src/native/build_linux.sh)
- [Windows and Linux packaging](../src/native/build_all.py)
