# FlatFLAC v1.1 CLI & Hybrid GPU Specification

## 1. Input / Output Workflows

- **Single file**: `flatflac input.flac -o output.flac [options]` (positional `flatflac input.flac output.flac` remains supported for v1.0 compatibility).
- **Directory batch**: `flatflac in_dir/ -o out_dir/ [--recursive] [-j N] [--skip-existing] [--keep-smaller]` preserves subdirectory layout. In-place replacement requires explicit `--in-place` and always writes atomically via temp file.
- **Standard pipes (`-`)**: supports `-` for stdin and/or stdout (`ffmpeg -i in.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --auto balanced -o out.flac`). Because FlatFLAC runs whole-track global RDO, stdin is buffered in RAM up to 256 MB and spilled to a temporary file above 256 MB before optimization.
- **Native formats**: 16/24-bit mono or stereo FLAC, WAV, and AIFF at 44.1 / 48 / 96 kHz. Unsupported formats (ALAC/M4A, APE, WavPack, 32-bit float, DSD, >2ch, 192 kHz) exit `2` and print a copy-pasteable `ffmpeg` pipe command to `stderr`.

## 2. CLI Flag Matrix

| Group | Flags | Behavior |
|---|---|---|
| Rate & Quality | `--auto <compact\|balanced\|quality>`, `--bitrate <kbps>`, `--snr <dB>`, `--max-bitrate <kbps>` | Mutually exclusive primary mode; `--max-bitrate` caps bitrate when combined with `--snr`/`--auto` |
| Batch & Safety | `-r/--recursive`, `-j/--jobs <N>`, `--skip-existing`, `--keep-smaller`, `--in-place` | File-level parallelism; skip existing outputs; copy original FLAC unchanged if output is not smaller |
| Verify & Guard | `--verify` / `--no-verify`, `--dry-run`, `--force` | `flac -s -t` post-write verification (default on); scan without writing; overwrite or bypass recompression guard (triggers on `ENCODER` tag or varying `wasted_bits > 0` with `min_wb != max_wb`, never on constant-padded 16-in-24/20-in-24 lossless masters) |
| Metadata | `--no-metadata`, `--no-encoder-tag` | By default copies all FLAC metadata (`VORBIS_COMMENT`, `REPLAYGAIN_*`, `PICTURE`, `CUESHEET`, `APPLICATION`), rebuilds valid `SEEKTABLE`, updates `STREAMINFO` MD5, writes `ENCODER` while preserving prior `ENCODER` as `ENCODER_ORIG` |
| Backend | `--backend <auto\|cpu\|vulkan\|opencl>`, `--device <idx>`, `--gpu-refine` / `--no-gpu-refine`, `--workers <1..4>` | `auto` uses CPU for single clips `< 30 s` and tries Vulkan → OpenCL → CPU for longer tracks / batch runs; `--gpu-refine` (default on) calibrates and refines top-3 boundary candidates with `libFLAC -8` (`0.00%–0.04%` gap vs. CPU); if `--no-gpu-refine` fails post-decode `float64` SNR verification, logs a `stderr` warning and automatically retries `--gpu-refine` (then `--backend cpu`) |
| Scripting | `--json`, `--trace`, `-q/--quiet`, `--no-progress` | Status/errors go to `stderr`; `stdout` emits only audio (`-o -`) or JSON / NDJSON (`--json`) |

## 3. Exit Codes

- `0`: All files succeeded (including `--keep-smaller` lossless copy and `--skip-existing`).
- `2`: Argument error, unsupported input format, unreadable path, existing output without `--force`, or recompression guard triggered.
- `3`: Bitrate/RDO constraint infeasible or encoding verification failed.
- `4`: I/O error, disk full, or interrupted by `SIGINT`/`SIGTERM` (residual `.flatflac.tmp` files cleaned automatically).
- `5`: Batch mode partial failure (some files succeeded, some failed; see NDJSON output for per-file status).

## 4. CPU Speedup & GPU Hybrid Architecture

### CPU Direct-$\lambda$ Engine (`--backend cpu`)
- Runs `setup()` once per track, maintains a persistent cross-probe `(frame_idx, k) -> (bytes, mse, packet)` cache, calibrates the shift window via ~10 ms Rust-only MSE secant probes (0 `libFLAC` passes), scans $\lambda$ in memory (~2 ms) along the $\beta = 0.8$ energy-weighted distortion-rate frontier until exact unweighted whole-track `snr_db >= goal`, and runs only 1 final `assemble()` + verification pass.
- **Measured `--snr 55` throughput**: `29.5–37.8× RT` on 4 full-length tracks (7.3–8.1× faster than v1.0.0's `4.0–4.9× RT`, with equal or slightly smaller bitrates).
- **Determinism**: `--backend cpu` guarantees bit-exact cross-platform PCM parity (`max_abs_diff = 0` Windows vs. Debian).

### Vulkan Compute & OpenCL Hybrid Backends (`--backend vulkan|opencl`)
- **Stage 1 (GPU — 1 dispatch)**: Computes exact integer `2^s` L/R + Mid-Side quantization, exact 64-bit integer 512-subblock MSE (`0.000e+00` drift vs. Rust, zero FP64, zero Vulkan extensions via `uvec2` carry-add), and exact integer `FIXED-2`/`FIXED-3` + diagonally stabilized FP32 `LPC-8` + 8-partition FLAC Rice bit estimation (`min(lpc8, fixed2, fixed3, verbatim)`) across all `(frame, k)` candidates.
- **Stage 2 (CPU Calibration + Top-3 Sparse Refinement — `--gpu-refine`, default ON)**:
  - Runs 1 initial RDO solve on GPU estimates, evaluates `libFLAC -8` on those chosen frames to fit a per-shift affine calibration (`a_k * R_gpu + b_k`), and identifies up to 3 top competing candidates per frame whose calibrated Lagrangian cost falls within a `12%` error margin of the local optimum.
  - Evaluates only those boundary candidates via multi-threaded `libFLAC -8`, writes exact packet bytes + compressed packets into the frame cache, re-solves exact global RDO (`< 2 ms`), and emits the already-cached winning FLAC packets with **zero extra final re-encode pass** (`--no-gpu-refine` skips Stage 2 for raw single-pass throughput).
- **Stage 3 (CPU — Assembly & Verify)**: Splices metadata/SEEKTABLE, updates `STREAMINFO` MD5, and runs `flac -s -t`.
- **Measured `--snr 55` throughput & accuracy (NVIDIA Quadro P2000)**:
  - Vulkan + `--gpu-refine` (default, `flatflac_rd.spv` embedded, zero SDK/compiler at runtime): **`43.9–56.0× RT`** (`11–14×` faster than v1.0.0), **`+0.00%` to `+0.04%`** bitrate delta vs. exact CPU across all 4 tracks (Beethoven *Pathétique*: `266.17` vs. `266.07 kbps`, `55.001 dB`), 100% `flac -t` compliant.
  - OpenCL + `--gpu-refine` (`OpenCL.dll` / `libOpenCL.so.1` via `ctypes`): identical **`+0.00%` to `+0.04%`** accuracy (`266.17 kbps` on Beethoven *Pathétique*).
  - Vulkan + `--no-gpu-refine`: **`66.7–81.8× RT`** (`16–20×` faster than v1.0.0), exact `55.000–55.002 dB` SNR, `+0.47%` to `+2.05%` bitrate delta. If post-decode `float64` verification ever falls below target SNR, the CLI logs a `stderr` warning and automatically falls back to `--gpu-refine` (and then `--backend cpu` if still needed).
