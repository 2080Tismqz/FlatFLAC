# Changelog

## 1.1.0 (2026-12-23)

- **7–8× faster CPU `--snr` / `--auto` mode (`29–38× RT`)**: Replaced 13-probe budget binary search with Rust-only MSE secant window calibration, cross-probe frame packet caching, and an in-memory direct-lambda SNR solver (`~9` `libFLAC` passes total, equal or smaller files than v1.0.0).
- **Hybrid GPU backends (`--backend vulkan|opencl|auto`)**:
  - Added zero-SDK Vulkan 1.1 Compute backend (`flatflac_vk`) with embedded precompiled SPIR-V (`flatflac_rd.spv`, zero FP64, zero Vulkan extensions, `0.000e+00` MSE parity with Rust): achieves **`67–82× RT`** on Quadro P2000 (`16–20×` faster than v1.0.0).
  - Added zero-dependency dynamic `ctypes` OpenCL 1.2+ backend (`flatflac_rd.cl`): **`51–62× RT`** on Quadro P2000.
  - Persistent GPU context reuse across files in batch mode; short single tracks (`< 30 s`) stay on CPU automatically under `--backend auto`.
- **Full RFC 9639 metadata preservation**: Copies `VORBIS_COMMENT` (including `REPLAYGAIN_*`, lyrics), `PICTURE` (cover art), `CUESHEET`, and `APPLICATION` blocks; rebuilds valid `SEEKTABLE` for new frame offsets; writes `ENCODER` while preserving prior `ENCODER` in `ENCODER_ORIG` (`--no-metadata` / `--no-encoder-tag` to disable).
- **Anti-recompression guard**: Blocks accidental re-encoding of prior FlatFLAC / lossyWAV files via tag inspection and leading-frame `wasted_bits > 0` detection (override with `--force`).
- **Production CLI workflows**:
  - Directory batch mode (`--recursive`, `-j/--jobs`, `--skip-existing`, `--keep-smaller`, `--in-place`, NDJSON `--json`, exit code `5` for partial batch failure).
  - Standard input/output pipe mode (`-`, RAM buffering up to 256 MB with temp spill for stdin).
  - Added `--max-bitrate` cap for `--snr`/`--auto`, `--verify`/`--no-verify`, `--dry-run`, `-q/--quiet`, `--no-progress`, mono & AIFF support, `SIGINT`/`SIGTERM` temp cleanup, Windows `\\?\` long paths, and automatic `ffmpeg` pipe hints for unsupported formats.

## 1.0.0 (2026-12-22)

- Initial standalone CLI release of **FlatFLAC** (`flatflac`).
- Fixed whole-file `--bitrate`, whole-track `--snr`, and `--auto` (`compact` 45 dB / `balanced` 55 dB / `quality` 65 dB).
- Native C statistics kernel (`flatflac_kernel`) and Rust integer-lattice kernel (`flatflac_rust`) with exact round-half-to-even parity and Mid-Side overflow fallback.
- Portable Windows x64 ZIP and Debian 12 amd64 `.deb` package with cross-platform PCM parity (`max_abs_diff = 0`).
