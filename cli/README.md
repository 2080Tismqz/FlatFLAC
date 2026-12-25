<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <strong>English</strong> | <a href="README.zh-CN.md">简体中文</a> | <a href="README.ja.md">日本語</a><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0"><strong>v1.3.0 Native C11 CLI + Standalone GUI</strong></a> · Windows x64 / Linux x86_64 · <a href="cli/GUI.md">GUI.md</a>
</p>

<br clear="left"/>

Deterministic, zero-weight integer RDO preprocessor for standard `libFLAC -8` (RFC 9639), rewritten in pure **C11** with **AVX2+FMA3**, embedded multi-blocksize **Vulkan 1.1 SPIR-V** / **OpenCL 1.2** GPU acceleration, a fixed-2048 **`--compat`** mode for legacy hardware players, and a millisecond-speed multi-threaded AVX2 `--analyze` auditor.

Reduces stereo 16/24-bit FLAC file size by **44.4%–79.1%** vs. untagged `libFLAC -8 (block 4096)` (**67.6%** mean bitrate reduction across 22 tracks at 55 dB SNR; median **`44.9× RT`**) while preserving **100% standard `.flac` decoding**, full metadata/cover art, `0` new clips, and `0` per-sample $T_{ijh}$ hard-bound violations. **Processing is lossy. Keep your originals.**

![FlatFLAC 1.3.0 GUI](docs/gui.png)

- **Releases (Win64 Standalone ZIP / Win64 CLI ZIP / Linux `.deb` & `.tar.gz`)**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0
- **Live Open ABX Test (EBU SQAM, updated to v1.3.0)**: https://2080tismqz.github.io/FlatFLAC/
- **CLI & Architecture Spec (`v1.3`)**: [docs/CLI_SPEC_v1.3.md](docs/CLI_SPEC_v1.3.md) · **Design Notes & Ablations**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## Quick Start & CLI Contract

Download prebuilt binaries from [Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0):
- **Windows x64 (Standalone GUI + CLI)** · `flatflac-1.3.0-win64-standalone.zip` (~21.9 MB) — Self-contained (zero Python or Qt installation required). Extract and open `FlatFLAC-GUI.exe`, or run `flatflac.exe`.
- **Windows x64 (CLI only)** · `flatflac-1.3.0-win64-cli.zip` (~0.4 MB) — Native C11 `flatflac.exe` + `libFLAC.dll`.
- **Debian / Ubuntu (Desktop GUI + CLI)** · `sudo apt install ./flatflac-desktop_1.3.0-1_amd64.deb` — Installs `/usr/bin/flatflac`, `/usr/bin/flatflac-gui`, app icon, and desktop entry (`libvulkan1` and `ocl-icd-libopencl1` remain optional in `Suggests:`).
- **Debian / Ubuntu (Headless CLI only)** · `sudo apt install ./flatflac_1.3.0-1_amd64.deb` — Zero X11/Qt/Vulkan dependencies.
- **Generic Linux (x86_64, glibc 2.28+)** · `flatflac-1.3.0-linux-amd64.tar.gz` — Portable binary + `flatflac-gui` launcher.

```sh
# Single file (default: variable-blocksize Track A, preserves tags/cover/SEEKTABLE)
flatflac input.flac -o output.flac --auto balanced --verify

# Legacy hardware player compatibility mode (strict fixed 2048 blocksize, blocking_strategy=0)
flatflac input.flac -o output.flac --auto balanced --compat --verify

# Directory batch with GPU acceleration & safety switches
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# Pipe from FFmpeg (stdin buffered for whole-track global RDO)
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# Standalone multi-threaded AVX2+FMA3 distortion & compliance audit (~9–15 ms compute)
flatflac output.flac --analyze input.flac --json
```

| Flag | Meaning & Unit | Range / Presets | Fallback & Exit Behavior |
|---|---|---|---|
| `--auto` / `--snr` | Whole-track full-band unweighted SNR floor (dB) | `compact` (50 dB), `balanced` (55 dB), `quality` (60 dB), or custom `> 10`; optional `--max-bitrate <kbps>` zero-rework cap | Exact whole-track SNR convergence; lossless/silence reports `is_lossless=true` |
| `--bitrate` | Whole-file average audio ceiling in decimal kbps | `> 32` (mutually exclusive with `--snr`/`--auto`) | Prefers lossless if within budget; exits `3` if infeasible |
| `--compat` | Strict fixed-2048 blocksize (`--fixed-blocksize`) | `blocking_strategy=0`, `min_blocksize == max_blocksize == 2048` | Disables variable-blocksize DAG for older car head-units / legacy hardware DAPs (`45–95× RT`) |
| `--backend` | Compute backend (`--device <idx>`, `--list-devices`) | `auto` (default), `cpu`, `vulkan`, `opencl` | `auto` uses CPU for clips `< 15 s` and tries Vulkan → OpenCL → CPU for longer tracks; GPU libraries are loaded dynamically at runtime |
| `--verify` / `--analyze` | In-process `libFLAC` CRC+MD5 decode + 8-thread AVX2 audit | Checks SNR, SegSNR, P10, P01, Worst512, clips, and $T_{ijh}$ hard bounds | Exits `3` on MD5/CRC error, new clip, or $T_{ijh}$ violation |
| Batch & Scripting | `-r`, `-j N`, `-w N`, `--skip-existing`, `--keep-smaller`, `--in-place`, `--no-metadata`, `--no-encoder-tag`, `--force`, `--dry-run`, `--json` | `stdout` emits only audio (`-o -`) or JSON/NDJSON; logs go to `stderr` | Exit codes: `0` ok, `2` bad args/format/recompression guard, `3` encode/verify fail, `4` I/O or signal, `5` partial batch |

**I/O Contract:** Natively supports 16/24-bit mono/stereo FLAC, WAV, and AIFF at 44.1 / 48 / 96 kHz (unsupported formats exit `2` with a ready-to-copy `ffmpeg` pipe command; benign trailing ID3v1/APEv2 bytes after complete FLAC streams are handled gracefully). Writes atomically via `<name>.flac.flatflac.tmp`, cleans temp files on `SIGINT`/`SIGTERM`, copies FLAC metadata/cover art while writing `ENCODER` / `ENCODER_ORIG`, and blocks accidental recompression of prior FlatFLAC/lossyWAV files (matching `ENCODER` tag or frame-varying `wasted_bits > 0`; constant-padded 16-in-24/20-in-24 lossless masters are never flagged) unless `--force` is passed.

---

## Method (v1.3.0 Pure-C11 Engine)

1. **Multi-Blocksize Shortest-Path DAG (`256..4608`, RFC 9639 Streamable Subset)**: Replaces fixed 2048-only framing with a dynamic-programming shortest path over `512`-grid subblocks (`256, 512, 1024, 1536, 2048, 3072, 4096, 4608`), combining independent L/R and exact integer D2 Mid-Side lifting (`2^s` lattice, zero psychoacoustic noise shaping). Passing `--compat` restricts the graph to strict fixed-2048 (`blocking_strategy = 0`).
2. **Multi-Blocksize Vulkan 1.1 / OpenCL 1.2 + Forward-Backward Margin Pruning**: A single `DEVICE_LOCAL` GPU dispatch evaluates exact 64-bit integer distortion and LPC-10 / FIXED-2 / FIXED-3 Rice bit estimates across all multi-phase `(blocksize, k)` candidates (`~345× RT` GPU throughput, median byte error `0.41%–0.65%`). Exact forward-backward Lagrangian margin pruning (`< 2 ms`) discards dominated edges so CPU `libFLAC -8` only meters competitive finalists.
3. **Joint Apodization Polish + $T_{ijh}$-Hard AVX2+FMA3 LPC-CD**: Refines winning frames with multi-window `libFLAC -8` apodization and bounded coordinate descent in the LPC residual domain while strictly enforcing per-512-subblock sample tolerance $T_{ijh}$ (`0` violations) and `0` new full-scale clips.
4. **Zero-Python Single Binary**: Compiled with Clang/Zig `-O3 -mavx2 -mfma -mbmi2` (`~310 KB` Win64 / `~260 KB` Linux ELF) with embedded SPIR-V/OpenCL kernels and dynamic runtime loading (`LoadLibrary` / `dlopen`) of `libFLAC`, Vulkan, and OpenCL.

*(See [docs/CLI_SPEC_v1.3.md](docs/CLI_SPEC_v1.3.md) and [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md) for full ablations, FSLAC comparisons, ALAC structural limits, and discontinued neural iterations.)*

---

## Benchmarks

*All numbers below are objective metrics; no listening-test claim is made yet.*

### 1. Unseen 6-Track Locked Masters vs. WavPack Hybrid, lossyWAV & FlatFLAC v1.1/v1.2
Evaluated on 6 locked stereo masters (4×24-bit + 2×16-bit, 44.1/48 kHz; common-overlap PCHIP BD-Rate with zero extrapolation; negative = FlatFLAC v1.3.0 uses less bitrate; [CSV](benchmarks/bd_summary_v130.csv)):

| Baseline (v1.3.0 vs. Rival) | 0–20 kHz In-band | Full SNR | SegSNR | P10 | P01 | HF LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−17.74%** | **−17.13%** | **−4.65%** | **−19.12%** | **−18.64%** | +16.97% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.43%** | **−15.92%** | **−3.74%** | **−17.41%** | **−20.20%** | +15.73% |
| **24-bit vs. lossyWAV + FLAC -8** | **−31.11%** | **−30.27%** | **−17.23%** | **−32.85%** | **−34.26%** | +3.58% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.64%** | **−30.09%** | **−6.90%** | **−32.75%** | **−33.37%** | +5.55% |
| **24-bit vs. FlatFLAC v1.1/v1.2** (`fixed 2048`) | **−1.02%** *(4/4)* | **−1.14%** *(4/4)* | **−1.08%** *(4/4)* | **−1.18%** *(4/4)* | **−1.30%** *(4/4)* | **−1.31%** *(4/4)* |
| **16-bit vs. FlatFLAC v1.1/v1.2** (`fixed 2048`) | **−0.79%** *(2/2)* | **−0.83%** *(2/2)* | **−0.77%** *(2/2)* | **−0.75%** *(2/2)* | **−0.90%** *(2/2)* | **−1.20%** *(2/2)* |

- **Compatibility Mode (`--compat`, fixed 2048)**: Still outperforms FlatFLAC v1.1/v1.2 (`−0.16%` to `−0.45%` BD-Rate across In-band / SNR / SegSNR / P10 / HF LSD) and achieves **−16.98% / −15.86%** In-band BD-Rate vs. WavPack Hybrid at **`75–94× RT`**.
- **Why HF LSD is higher vs. WavPack (`+15.73%` / `+16.97%`)**: **Not** high-frequency roll-off or low-pass filtering. HF LSD is a log-ratio error metric (lower is better) that weights near-silent troughs similarly to loud bins; **96.69%** of the net gap vs. WavPack originates in **12–20 kHz bins below −80 dB**, where flat quantization noise raises the log ratio (on the public 24-bit/96 kHz panel, HF LSD reverses to **−7.29%** vs. WavPack; [decomposition plot](docs/assets/joint.png)). For a direct ear check, see the [Open ABX Test](https://2080tismqz.github.io/FlatFLAC/).

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="Unseen 6-track 0-20 kHz SNR vs actual file bitrate (v1.3.0 vs v1.1/v1.2, WavPack, lossyWAV)" width="92%" />
</p>

<p align="center">
  <img src="docs/assets/v130_upgrade.png" alt="FlatFLAC v1.3.0 compression gain over v1.1/v1.2 and throughput evolution" width="92%" />
</p>

### 2. Whole-Track vs. Local Chunk Allocation
On a 24-bit/48 kHz vocal track at 440 kbps, **FlatFLAC v1.3.0** reaches **53.67 dB** full-band SNR (**+1.08 dB** over `v1.1` whole-track at `52.59 dB`, **+9.91 dB** over 5.46 s chunk-budgeted allocation at `43.76 dB`, and **+10.40 dB** over the chunk-fixed baseline at `43.27 dB`):

<p align="center">
  <img src="docs/assets/allocation.png" alt="Whole-track v1.3.0 vs v1.1 vs chunk-budgeted rate and SNR profile" width="88%" />
</p>

### 3. Throughput & Private-Library Summary (`--snr 55`, Native C11 CPU vs. Quadro P2000 GPU)
Across 4 full-length tracks (23 min total, 16/24-bit, `0` clips, `0` $T_{ijh}$ violations, 100% `flac -t` pass; [CSV](benchmarks/throughput4_v130.csv)):

| Track (`--snr 55`, Private Audio Excluded) | Spec | Untagged `FLAC -8` (`4096`) | v1.1.1 Vulkan (`kbps`) | **v1.3.0 C11 CPU** (`kbps`) | **v1.3.0 Vulkan** (`kbps`) | **v1.3.0 Compat-VK** (`fixed 2048`) |
|---|---|---:|---:|---:|---:|---:|
| Beethoven *Pathétique* Mvt. 1 | 16b / 44.1k | 461.1k | 56.0× (`266.2k`) | 33.3× (`256.4k`) | **39.8× (`256.3k`)** | **45.1× (`261.0k`)** |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 52.2× (`401.3k`) | 52.4× (`396.5k`) | **54.4× (`396.5k`)** | **95.4× (`400.0k`)** |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 43.9× (`511.1k`) | 41.4× (`506.6k`) | **47.7× (`506.2k`)** | **77.4× (`510.8k`)** |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 54.7× (`439.0k`) | 48.2× (`436.1k`) | **47.1× (`435.8k`)** | **91.1× (`438.4k`)** |

- **Multi-Threaded AVX2+FMA3 Audit (`--analyze` / `--verify`)**: Full-track distortion + clip + $T_{ijh}$ scoring takes **9–15 ms** (`>13,000× RT`) on a 202 s 24-bit/48 kHz track (~0.3–0.4 s including in-process `libFLAC` CRC/MD5 decoding).
- **22-Track Private Library (`--auto balanced`, 55 dB SNR)**: Mean **454.2 kbps** vs. **1,403.6 kbps** untagged `libFLAC -8 (block 4096)` = **−67.6%** (range **44.4%–79.1%**; `22/22` smaller than v1.1, `22/22` `flac -t` pass, `0` new clips, `0` $T_{ijh}$ violations; median **`44.9× RT`** at 55 dB and **`47.1× RT`** at 440 kbps; no private audio in repo): [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv).
- At 55 dB, the 22-track equal-weight mean of individual reductions is **65.09%** vs. `FLAC -8 (block 4096)` and **65.15%** vs. `FLAC -8 (block 2048)` (67.6% is the ratio of mean bitrates): [benchmarks/block_size.csv](benchmarks/block_size.csv).

---

## Open ABX Listening Demo

Open community listening & blind-test demonstration on 6 public **EBU SQAM** clips encoded with **FlatFLAC v1.3.0** (`--auto balanced`, native Web Audio FLAC decoding, click-free A/B/X switching; current community sample size does not constitute a formal statistical conclusion): **https://2080tismqz.github.io/FlatFLAC/**  
Records discrimination (`X = A/B`, binomial *p*-value) and preference separately; submitting opens a pre-filled GitHub Issue automatically validated and aggregated by GitHub Actions.

---

## Limitations

- **Scope**: Built for 400–600 kbps archival/portable audio inside standard FLAC; not a replacement for Opus at 128–256 kbps where FLAC playback compatibility is unnecessary.
- **FLAC-specific (no ALAC port)**: Relies on FLAC's native per-subframe `wasted_bits` bit-shift; standard ALAC lacks this field, so `2^s` lattice quantization increases ALAC file size ([ALAC empirical analysis](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)).
- **CPU ISA & Sample Rates (`v1.3.0`)**: Prebuilt x86_64 binaries target `x86-64-v3` (AVX2+FMA3+BMI2, Intel Haswell 2013+ / AMD Excavator/Zen 2015+) and natively support 44.1 / 48 / 96 kHz mono/stereo 16/24-bit WAV, FLAC, and AIFF.

---

## Build from Source & License

```sh
# Linux x86_64 native build (requires gcc or clang and libflac12/14 at runtime; no Vulkan/OpenCL SDK)
sh src/native/build_linux.sh

# Windows x64 + Linux x86_64 cross-build & packaging (requires Python 3.12, ziglang, PyQt6, PyInstaller)
python src/native/build_all.py

# Native C11 CLI verification suite
python src/native/test_c_cli.py
```

Source code is licensed under the [Apache License 2.0](LICENSE). Third-party EBU Tech 3253 (SQAM) test clips under [docs/audio/](docs/audio/README.md) are excluded from the Apache-2.0 license and included solely for non-commercial codec evaluation and ABX demonstration (see [NOTICE](NOTICE)).
