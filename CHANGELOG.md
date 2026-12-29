# Changelog

## 1.4.1

- **Mono full-range rail and bound fix:** Replaced signed right shift in `mono_sample()` with exact floor division (`ff_floor_div_pow2`) and per-sample `s_cap` validation against `T_sub` and signed PCM rails (`24/24` mono/stereo stress pass, `0` new clips, `0` bound violations). Tested stereo main streams match 1.4.0 with the version tag disabled.
- **DualStream sidecar (`.flatflacc`, off by default):**
  - Added `--dualstream`, `--correction <path>`, `--verify-pair <main.flac>`, `--restore <main.flac> -o <out.flac|out.wav>`, and `-f` alias for `--force`.
  - 140-byte little-endian `FFDS` v1 header carrying Header/Payload CRC-32, SHA-256 (`base_pcm_id`, `orig_pcm_id`), and RFC 1321 MD5 (`base_pcm_md5`, `orig_pcm_md5`). Verification and restore fail on any digest, length, CRC, or signed-rail range error; retagging main `.flac` remains valid.
  - 256-frame residual blocks with zero-block shortcut, per-block `wasted_bits` stripping (fixes 16-in-24 bloat), Truncated Binary, Golomb-Rice, and rotated $qD_2$ stereo M/S parity coding. Includes generation self-verification and two create-only writes with rollback on main-file failure.
  - `--restore` writes lossless `.flac` (preserving tags, cover art, cuesheet, and rebuilt `SEEKTABLE`, verified against `orig_pcm_md5`) or RIFF/WAVE `.wav`.
  - DualStream encoding always audits the main stream. Neither file can be replaced, even with `--force`. Choose a fresh name for the pair.
  - Added Linux non-overwrite commit fallback for filesystems without hard-link support (`EPERM`/`EOPNOTSUPP`/`EXDEV`).
- **Desktop GUI 1.4.1 (ZH / EN):**
  - Added DualStream tab for pair verification and one-click FLAC / WAV restore, separate DualStream toggle on Encode, pair-aware conflict numbering, and right-click queue handoff.
  - Fixed ZH/EN header tab clipping and layout jump, stale auto-fill paths on file switch, stale KPI badges on failure, and empty-input validation.

## 1.4.0

- Double-click a queue row to reveal its source file. The conflict dialog now has readable dark colors and localized controls, including expanded details.

- Cap the savings credited to each final packet swap at the remaining byte deficit. The CLI reports the initial excess in JSON as `repair_excess_bytes`. Hover over the output bitrate in the GUI to inspect the core byte budget and any final correction.

- Compare input and output file sizes per track and in the queue total. Auto selects the default GPU without inheriting a manual device index.
- Expand folder imports into a checkable queue, run concurrent tracks under a shared worker budget and show active jobs. Limit CLI batch and verification workers accordingly.
- Add numbered collision handling with one confirmation dialog, a reset to `flatflac_output`, and GPU selection by device name. The GUI custom SNR range starts at the 30.79 dB quantization estimate.

- Improve the advanced panel on high-DPI displays with separate step buttons, readable numbers and a two-row options grid. Keep skip and overwrite mutually exclusive. Synchronize device indices and show the start of long commands while copying the full path.
- Keep the exact half-integer stereo midpoint during bounded LPC coordinate descent. The per-channel error checks still apply at the PCM rails.
- Measure the selected FLAC packets again after refinement. Repair over-budget selections where possible and reject infeasible encodes before writing. JSON exposes `core_bytes`, `budget_bytes` and `equal_screen`.
- Reuse scratch space in AVX2 workers, batch Vulkan dispatches and reduce OpenCL synchronization. The GPU screens candidates. Final decisions use measured FLAC bytes on the CPU.
- Add the optional `--equal-screen` research search. The default search radius remains one. Use `--compat` for older hardware or Android decoders requiring fixed 2048-sample frames.
- Build the native CLI and desktop app from this tree on Windows. Add reproducible signal, budget and cross-decoder tests in `src/native/test_limits.py`.

## 1.3.0 (2026-12-26)

- **Pure-C11 Zero-Python Native CLI (`flatflac.exe` / Linux `flatflac` ELF)**:
  - Rewrote the entire encoder, metadata/SEEKTABLE engine, RFC 1321 MD5, WAV/AIFF/FLAC I/O, and batch runner in pure C11 (`~310 KB` Win64 / `~260 KB` Linux ELF, glibc 2.28+, zero external SDKs, dynamic `LoadLibrary`/`dlopen` of `libFLAC`, Vulkan 1.1, and OpenCL 1.2).
  - Handles real-world FLAC files with benign trailing ID3v1/APEv2 bytes after complete `STREAMINFO` sample decoding.
- **Variable-Blocksize Shortest-Path DAG + Joint Apodization + $T_{ijh}$-Hard LPC-CD**:
  - Upgraded from fixed-2048 framing to RFC 9639 Streamable Subset multi-blocksize shortest-path DP (`256..4608`), combined with D2 integer Mid-Side lifting, multi-window `libFLAC -8` joint polish, and AVX2+FMA3 LPC-domain coordinate descent strictly respecting per-512-subblock sample tolerance $T_{ijh}$ (`0` violations, `0` new clips).
  - Unanimously outperforms FlatFLAC v1.1/v1.2 across **6/6 metrics** on the unseen 6-track locked masters (`−1.02%` to `−1.31%` 24-bit BD-Rate, `−0.75%` to `−1.20%` 16-bit BD-Rate, including HF LSD) and reduces 22-track 55 dB mean bitrate from `459.3` → **`454.2 kbps`** (**−67.6%** vs. untagged `FLAC -8 (4096)`, median **`44.9× RT`**).
- **New Multi-Blocksize Vulkan 1.1 SPIR-V & OpenCL 1.2 Kernels + Margin Pruning**:
  - Replaced the legacy 2048-only proxy shader with a native `256..4608` `DEVICE_LOCAL` subgroup-accelerated SPIR-V kernel (`dag_rd_vk.comp`, `0.41%–0.65%` median byte error, `~345× RT` GPU throughput) paired with `< 2 ms` forward-backward Lagrangian margin pruning.
- **Fixed-2048 Compatibility Mode (`--compat` / `--fixed-blocksize`)**:
  - Emits strict `blocking_strategy = 0`, `min_blocksize == max_blocksize == 2048` frames with sequential UTF-8 frame numbering and byte-exact `SEEKTABLE` for legacy car head-units and hardware players (`45–95× RT`, still beating v1.1/v1.2 by `−0.16%` to `−0.45%`).
- **Multi-Threaded AVX2+FMA3 Auditor (`--analyze <ref>` & `--verify`) + `--list-devices`**:
  - In-process `libFLAC` CRC/MD5 check + up to 8 threads for AVX2+FMA3 distortion, clip, and $T_{ijh}$ audit runs in **9–15 ms** (`>13,000× RT`, ~0.4 s total including dual-track decode).
- **Minimalist Cross-Platform GUI 1.3.0 + New Project Icon + Standalone Win64 & Split Linux `.deb` Packages**:
  - Redesigned GUI from scratch in a dark-obsidian + electric-cyan aesthetic matching the new FlatFLAC icon: drag-and-drop multi-file/folder queue, 1-click quality presets, inline **CPU / GPU (Vulkan / OpenCL)** hardware selector with auto-detected GPU names, `--compat` toggle, collapsible Advanced drawer, and integrated **Analyze** KPI dashboard.
  - Windows `flatflac-1.3.0-win64-standalone.zip` (~21.9 MB) now bundles Python 3.12 + trimmed PyQt6 (zero environment setup needed on target PCs); Linux ships split `flatflac_1.3.0-1_amd64.deb` (headless CLI) and `flatflac-desktop_1.3.0-1_amd64.deb` (CLI + GUI + icon + `.desktop`).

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
