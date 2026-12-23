# FlatFLAC v1.1 CLI & Hybrid GPU Specification

## 1. Input / Output Workflows

- **Single file**: `flatflac input.flac -o output.flac [options]` (positional `flatflac input.flac output.flac` remains supported for v1.0 compatibility).
- **Directory batch**: `flatflac in_dir/ -o out_dir/ [--recursive] [-j N] [--skip-existing] [--keep-smaller]` preserves subdirectory layout. In-place replacement requires explicit `--in-place` and always writes atomically via temp file.
- **Standard pipes (`-`)**: supports `-` for stdin and/or stdout (`ffmpeg -i in.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --auto balanced -o out.flac`). Because FlatFLAC runs whole-track global RDO, stdin is buffered in RAM up to 256 MB and spilled to a temporary file above 256 MB before optimization.
- **Native formats**: 16/24-bit mono or stereo FLAC, WAV, and AIFF at 44.1 / 48 kHz. Unsupported formats (ALAC/M4A, APE, WavPack, 32-bit float, DSD, >2ch, 96 kHz) exit `2` and print a copy-pasteable `ffmpeg` pipe command to `stderr`.

## 2. CLI Flag Matrix

| Group | Flags | Behavior |
|---|---|---|
| Rate & Quality | `--auto <compact\|balanced\|quality>`, `--bitrate <kbps>`, `--snr <dB>`, `--max-bitrate <kbps>` | Mutually exclusive primary mode; `--max-bitrate` caps bitrate when combined with `--snr`/`--auto` |
| Batch & Safety | `-r/--recursive`, `-j/--jobs <N>`, `--skip-existing`, `--keep-smaller`, `--in-place` | File-level parallelism; skip existing outputs; copy original FLAC unchanged if output is not smaller |
| Verify & Guard | `--verify` / `--no-verify`, `--dry-run`, `--force` | `flac -s -t` post-write verification (default on); scan without writing; overwrite or bypass recompression guard |
| Metadata | `--no-metadata`, `--no-encoder-tag` | By default copies all FLAC metadata (`VORBIS_COMMENT`, `REPLAYGAIN_*`, `PICTURE`, `CUESHEET`, `APPLICATION`), rebuilds valid `SEEKTABLE`, updates `STREAMINFO` MD5, writes `ENCODER` while preserving prior `ENCODER` as `ENCODER_ORIG` |
| Backend | `--backend <auto\|cpu\|vulkan\|opencl>`, `--device <idx>`, `--workers <1..4>` | `auto` uses CPU for single clips `< 30 s` and tries Vulkan → OpenCL → CPU for longer tracks / batch runs |
| Scripting | `--json`, `--trace`, `-q/--quiet`, `--no-progress` | Status/errors go to `stderr`; `stdout` emits only audio (`-o -`) or JSON / NDJSON (`--json`) |

## 3. Exit Codes

- `0`: All files succeeded (including `--keep-smaller` lossless copy and `--skip-existing`).
- `2`: Argument error, unsupported input format, unreadable path, existing output without `--force`, or recompression guard triggered.
- `3`: Bitrate/RDO constraint infeasible or encoding verification failed.
- `4`: I/O error, disk full, or interrupted by `SIGINT`/`SIGTERM` (residual `.flatflac.tmp` files cleaned automatically).
- `5`: Batch mode partial failure (some files succeeded, some failed; see NDJSON output for per-file status).

## 4. CPU Speedup & GPU Hybrid Architecture

### CPU Direct-$\lambda$ Engine (`--backend cpu`)
- Runs `setup()` once per track, maintains a persistent cross-probe `(frame_idx, k) -> (bytes, mse, packet)` cache, calibrates the shift window via ~10 ms Rust-only MSE secant probes (0 `libFLAC` passes), solves exact minimum-byte `SNR >= goal` directly in memory on $\lambda$ (~2 ms), and runs only 1 final `assemble()` + verification pass.
- **Measured `--snr 55` throughput**: `29.5–37.8× RT` on 4 full-length tracks (7.3–8.1× faster than v1.0.0's `4.0–4.9× RT`, with equal or slightly smaller bitrates).
- **Determinism**: `--backend cpu` guarantees bit-exact cross-platform PCM parity (`max_abs_diff = 0` Windows vs. Debian).

### Vulkan Compute & OpenCL Hybrid Backends (`--backend vulkan|opencl`)
- **Stage 1 (GPU — 1 dispatch)**: Computes exact integer `2^s` L/R + Mid-Side quantization, exact 64-bit integer 512-subblock MSE (`0.000e+00` drift vs. Rust, zero FP64, zero Vulkan extensions via `uvec2` carry-add), and FP32 Tukey autocorrelation + Levinson-Durbin LPC-12 + 8-partition FLAC Rice bit estimation across all `(frame, k)` candidates.
- **Stage 2 (CPU — `< 2 ms`)**: Solves global Lagrangian RDO on the GPU-returned R-D matrix.
- **Stage 3 (CPU — 1 pass)**: Encodes only the single chosen frame sequence via real `libFLAC -8`, splices metadata/SEEKTABLE, and runs `flac -s -t`.
- **Measured `--snr 55` throughput (NVIDIA Quadro P2000)**:
  - Vulkan (`flatflac_rd.spv` embedded, zero SDK/compiler at runtime): **`66.7–81.8× RT`** (`325–765 ms` GPU dispatch, `2.1–2.8×` faster than v1.1 CPU, `16–20×` faster than v1.0.0).
  - OpenCL (`OpenCL.dll` / `libOpenCL.so.1` via `ctypes`): **`51.4–61.7× RT`**.
  - Accuracy vs. exact CPU `libFLAC -8`: exact `55.000–55.002 dB` SNR (`0.000e+00` MSE diff), `+0.47%` to `+0.52%` bitrate delta on pop/rock/EDM (`+2.05%` on solo classical piano), 100% `flac -t` compliant.
