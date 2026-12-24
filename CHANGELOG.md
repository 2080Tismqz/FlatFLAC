# Changelog

**FlatFLAC 1.2.0** For encoding efficiency, the default is Vulkan with refinement (Vulkan-refine) for both single files and batches, falling back to CPU if Vulkan cannot initialize. For the paper baseline use --backend cpu --no-metadata --no-encoder-tag with the same source and bitrate. OpenCL remains available explicitly. Fixed-rate retry is on by default. Use --no-gap-retry or clear Fixed-rate retry in the GUI to disable extra fine-scale probes on CPU and refined GPU. This switch does not affect SNR mode. Saved GUI preferences are respected.

## 1.2.0

**1.2.0 refresh** CPU metering now defaults to 8 workers per track (range 1–16, `--workers`). Saved GUI choices are retained. When a capped SNR target is missed, the encoder can measure missing quantization steps and redistribute bytes. JSON `partial_snr_capped` means SNR improved but remains below target. Refined GPU encoding retries an over-budget selection with additional measured packets.

When a bitrate cap prevents the first whole-track SNR allocation from meeting its target, FlatFLAC now searches the measured FLAC packets again. This applies to CPU, Vulkan and OpenCL with refinement. Run with --snr or --auto plus --max-bitrate. The JSON reason snr_recovered means that another allocation met the target without increasing the capped audio size. If no guarded solution is found, the bitrate ceiling still takes priority. Explicit bitrate mode, uncapped SNR and --no-gpu-refine keep their previous allocation paths.

The source checkout now recognizes GPU backends even when cli/PORTABLE.md is present.

## 1.1.4

- The GUI defaults to Music and preserves the original stem. Existing names get numbered by default, including batch collisions. CLI users can select `--auto-rename`.
- Added a matched 2048-sample lossless reference for the archived 22-track benchmark.

## 1.1.3

- CLI and GUI now ship together on Windows x64 and Debian 12 amd64. Both report 1.1.3.
- Removed the 96 kHz input restriction for 16/24-bit mono and stereo FLAC, WAV and AIFF. Native rates are 44.1, 48 and 96 kHz.
- Added a portable Python/NumPy CPU package with optional PyQt6 GUI, using system libFLAC and flac.
- This release supersedes the withdrawn 1.1.2GUI build.

## 1.1.2 (2026-12-23)

- **Automatic safety fallback for `--no-gpu-refine`**: If post-decode `float64` SNR verification fails under `--no-gpu-refine`, `flatflac` now logs a warning to `stderr` and automatically retries with `--gpu-refine` (falling back to `--backend cpu` if still below target) instead of aborting.
- **Tighter anti-recompression guard (zero false positives on 16-in-24 lossless discs)**: Constant non-zero `wasted_bits` across all leading active frames (e.g., 16-bit or 20-bit masters zero-padded into a 24-bit container) is no longer flagged; heuristic blocking now requires inter-frame `wasted_bits` variation (`min_wb != max_wb`) in addition to `ENCODER` tag matching.
- **Exact solver documentation & benchmark wording alignment**:
  - Updated `solve_snr_lagrangian()` docstring/comments to accurately describe scanning λ along the β = 0.8 weighted distortion-rate frontier until exact unweighted full-band `snr_db >= goal` (no mathematical change).
  - Unified `--no-gpu-refine` delta wording (`+0.47%–+2.05%`), clarified `FlatFLAC (block 2048)` vs. `untagged libFLAC -8 (block 4096)` baseline, distinguished `v1.0.0` `auto55_rt` in `benchmarks/private_benchmark.csv` from `v1.1.1` 4-track throughput, and framed the Open ABX page as a community listening demo.
- **Packaging, licensing & automated regression tests**:
  - Added `Suggests: libvulkan1` (never in `Depends:`) to Debian packaging so headless servers do not pull Vulkan packages.
  - Added root `NOTICE` and `docs/audio/README.md` documenting third-party EBU Tech 3253 (SQAM) audio provenance and exclusion from Apache-2.0.
  - Added lightweight synthetic regression suite `tests/` and restored `cli/qa.py` compatibility (`run()` wrapper).

## 1.1.1 (2026-12-23)

- **Near-zero GPU-vs-CPU bitrate gap (`+0.00%` to `+0.04%`) via Top-3 Calibrated Sparse Refinement**:
  - Upgraded both Vulkan SPIR-V (`flatflac_rd.spv`) and OpenCL (`flatflac_rd.cl`) kernels with exact integer `FIXED-2` / `FIXED-3` predictors and diagonally stabilized FP32 `LPC-8` (`min(lpc8, fixed2, fixed3, verbatim)`), eliminating narrowband Levinson-Durbin instability on solo classical piano.
  - Added affine per-shift calibration plus sparse `libFLAC -8` top-3 candidate refinement (`--gpu-refine`, enabled by default on GPU backends), reusing the already-encoded winning packets with zero extra re-encode pass.
  - Reduced the Quadro P2000 `--snr 55` bitrate gap vs. exact CPU from `+2.05%` down to **`+0.04%`** on Beethoven *Pathétique* (`266.17` vs. `266.07 kbps`, `56.0× RT`) and from `+0.47%–+0.52%` down to **`0.00%`** on pop/rock/EDM (`43.9–54.7× RT`).
  - Added `--gpu-refine` / `--no-gpu-refine` CLI switch (and `gpu_refine` JSON field) so users can trade the `0.00%–0.04%` match for raw **`67–82× RT`** unrefined GPU throughput when desired.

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
