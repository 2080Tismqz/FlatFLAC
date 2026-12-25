# FlatFLAC v1.3.0 Native C11 CLI & Architecture Specification

## 1. Overview & Binary Packaging

FlatFLAC v1.3.0 replaces the v1.1 Python/Rust orchestration layer with a single pure-C11 executable (`~310 KB` Win64 / `~260 KB` Linux x86_64 ELF, `glibc 2.28+`, `-O3 -mavx2 -mfma -mbmi2`).
- **Embedded GPU Kernels**: Multi-blocksize Vulkan 1.1 SPIR-V (`dag_rd_vk_spv.h`) and OpenCL 1.2 C source (`dag_rd_ocl_src.h`) are compiled directly into the binary — zero shader compiler or GPU SDK required at runtime.
- **Dynamic Runtime Loading**: `libFLAC` (`libFLAC.dll` / `libFLAC.so.14|12|11|8|.so`), Vulkan (`vulkan-1.dll` / `libvulkan.so.1`), and OpenCL (`OpenCL.dll` / `libOpenCL.so.1`) are loaded via `LoadLibrary` / `dlopen`. Headless Linux servers with no GPU drivers run CPU AVX2 cleanly with zero missing-library errors.

## 2. CLI Flag Matrix

| Group | Flags | Behavior |
|---|---|---|
| Rate & Quality | `--auto <compact\|balanced\|quality>`, `--snr <dB>`, `--bitrate <kbps>`, `--max-bitrate <kbps>` | Mutually exclusive primary mode (`50 / 55 / 60 dB` presets); `--max-bitrate` enforces a zero-rework ceiling in `--snr`/`--auto` mode |
| Framing Mode | `--compat` / `--fixed-blocksize` | Default uses RFC 9639 variable-blocksize shortest-path DAG (`256..4608`, `blocking_strategy=1`); `--compat` locks strict fixed-2048 frames (`blocking_strategy=0`, `min_blocksize == max_blocksize == 2048`) |
| Hardware | `--backend <auto\|cpu\|vulkan\|opencl>`, `--device <idx>`, `--list-devices`, `-w/--workers <N>` | `auto` uses CPU `< 15 s` and tries Vulkan → OpenCL → CPU on longer tracks; `--list-devices` outputs detected hardware JSON |
| Audit & Verify | `--verify`, `--analyze <ref>` | In-process `libFLAC` CRC/MD5 decode + 8-thread AVX2+FMA3 SNR / SegSNR / P10 / P01 / Worst512 / clip / $T_{ijh}$ audit (`~9–15 ms` compute) |
| Batch & Safety | `-r/--recursive`, `-j/--jobs <N>`, `--skip-existing`, `--keep-smaller`, `--in-place`, `--force`, `--dry-run`, `--no-metadata`, `--no-encoder-tag`, `--json`, `-q/--quiet` | Preserves folder trees; atomic `.flatflac.tmp` writes with `SIGINT`/`SIGTERM` cleanup; full metadata + rebuilt `SEEKTABLE`; anti-recompression guard ignores constant-padded 16-in-24/20-in-24 lossless masters |

## 3. Exit Codes

- `0`: All files succeeded (including `--keep-smaller` lossless copy and `--skip-existing`).
- `2`: Invalid arguments, unsupported input format (prints copyable `ffmpeg` pipe command), unreadable input, output exists without `--force`, or recompression guard triggered.
- `3`: Bitrate/RDO constraint infeasible or `--verify` / `--analyze` compliance failure (MD5 mismatch, new clip, or $T_{ijh}$ violation).
- `4`: I/O write failure, OOM, missing `libFLAC`, or `SIGINT`/`SIGTERM` interruption.
- `5`: Batch mode partial failure (some files succeeded, some failed).

## 4. Pipeline & Measured Performance

1. **Stage 0 (AVX2+FMA3 Subblock Stats, ~5 ms)**: Single-pass per-512 energy weights ($\alpha = 0.8$), per-subblock single-sample bound $T_{ijh}$, peak headroom, and total signal energy.
2. **Stage 1 (Multi-Blocksize Screening + Margin Pruning)**:
   - GPU (`vulkan` / `opencl`): Persistent `DEVICE_LOCAL` VRAM upload + single-dispatch `256..4608` LPC-10/FIXED-2/3 Rice estimation (`~345× RT` on Quadro P2000, `0.41%–0.65%` median byte error) overlapped with CPU calibration anchors, followed by `< 2 ms` forward-backward Lagrangian margin pruning.
   - CPU (`cpu`): Multi-threaded AVX2+FMA3 sparse multi-phase DAG metering with zero-GIL in-process `libFLAC`.
3. **Stage 2 & 3 (Joint Polish + $T_{ijh}$-Hard LPC-CD)**: Multi-window `libFLAC -8` apodization polish + bounded AVX2+FMA3 coordinate descent strictly enforcing $T_{ijh}$ and zero new clips.
4. **Stage 4 (Framing, MD5 & Metadata)**: Pure-C variable-blocksize or fixed-2048 reframing (CRC-8/CRC-16), RFC 1321 PCM MD5, exact `SEEKTABLE` reconstruction, and lossless metadata splicing.
