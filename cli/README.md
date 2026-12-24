# FlatFLAC

**1.2.0 (S24)** Fixed bitrate on CPU and refined GPU now probes missing low quantization indices when many frames hit the search edge. A replacement must use no extra bytes, reduce both weighted and total squared error, and preserve internal mean, P01 and P10 block scores. This can add encoding work. Individual frames can still regress. SNR mode is unchanged.

**1.2.0 refresh (S20)** CPU metering now defaults to 8 workers per track (range 1–16, `--workers`). Saved GUI choices are retained. When a capped SNR target is missed, the encoder can measure missing quantization steps and redistribute bytes. JSON `partial_snr_capped` means SNR improved but remains below target. Refined GPU encoding retries an over-budget selection with additional measured packets.

**1.2.0** When a bitrate cap prevents the first whole-track SNR allocation from meeting its target, FlatFLAC now searches the measured FLAC packets again. This applies to CPU, Vulkan and OpenCL with refinement. Run with --snr or --auto plus --max-bitrate. The JSON reason snr_recovered means that another allocation met the target without increasing the capped audio size. If no guarded solution is found, the bitrate ceiling still takes priority. Explicit bitrate mode, uncapped SNR and --no-gpu-refine keep their previous allocation paths.

**English** | [简体中文](README.zh-CN.md) | [日本語](README.ja.md)


**The GUI saves to your Music folder by default.** Original names are kept with a .flac extension. Auto-rename adds ` (1)`, ` (2)`, etc. on conflicts. Batch jobs preserve relative folders. The CLI offers `--auto-rename`. Both interfaces accept 96 kHz audio.

Drop a file or folder into the window and choose an average bitrate or a whole-track SNR target. The 45, 55 and 65 dB presets use both channels over the full track. A bitrate cap takes priority. **Processing is lossy. Keep your originals.**

[FlatFLAC-1.2.0-python.zip](https://github.com/2080Tismqz/FlatFLAC/releases/download/v1.2.0/FlatFLAC-1.2.0-python.zip) · [Portable Python CPU package and dependencies](https://github.com/2080Tismqz/FlatFLAC/blob/v1.2.0/cli/PORTABLE.md)


Deterministic, zero-weight integer RDO preprocessor for standard `libFLAC -8` (RFC 9639) with optional Vulkan Compute & OpenCL GPU acceleration.  
Reduces stereo 16/24-bit FLAC file size by **42%–78%** vs. untagged `libFLAC -8` (`block 4096`; FlatFLAC uses `block 2048`; **67.3%** reduction in mean bitrate across 22 tracks at 55 dB SNR) with **100% standard `.flac` playback**, full metadata/cover-art preservation, whole-track bitrate/SNR control, **`29–38× RT`** CPU throughput, and **`44–56× RT`** Vulkan GPU hybrid throughput (**`0.00%–0.04%`** bitrate delta vs. exact CPU; **`67–82× RT`** with `--no-gpu-refine`).

- **Releases (Win64 ZIP / Debian 12 `.deb`)**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0
- **Live Open ABX Test (EBU SQAM)**: https://2080tismqz.github.io/FlatFLAC/
- **CLI & GPU Spec (`v1.1`)**: [docs/CLI_SPEC_v1.1.md](docs/CLI_SPEC_v1.1.md) · **Design Notes & Ablations**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## Quick Start & CLI Contract

Download prebuilt binaries from [Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0):
- **Windows x64** · `FlatFLAC-1.2.0-win64.zip` — Extract the entire ZIP and open `FlatFLAC-GUI.exe`. Use `flatflac.exe` for the CLI.
- **Debian 12 (amd64)** · `sudo apt install ./flatflac_1.2.0-3_amd64.deb` — Open FlatFLAC from the applications menu or run `flatflac-gui`.

```sh
# Single file (preserves tags, ReplayGain, cover art, rebuilt SEEKTABLE)
flatflac input.flac -o output.flac --auto balanced

# Directory batch with GPU acceleration & safety switches
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# Pipe from FFmpeg (buffers full track in RAM / temp file for whole-track RDO)
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac
```

| Flag | Meaning & Unit | Range / Presets | Fallback & Exit Behavior |
|---|---|---|---|
| `--auto` / `--snr` | Whole-track full-band SNR floor in dB (`float64` decode-verified) | `compact` (45 dB), `balanced` (55 dB), `quality` (65 dB), or custom `> 0`; optional `--max-bitrate <kbps>` cap | Targets the requested SNR subject to any bitrate cap; lossless/silence reports `exact=true, snr_db=null` |
| `--bitrate` | Whole-file average ceiling in decimal kbps (`bytes <= round(kbps * 125 * frames / sr)`) | `> 0` (mutually exclusive with `--snr`/`--auto`) | Prefers lossless if within budget; exits `3` without writing if infeasible |
| `--backend` | R-D table estimator backend (`--device <idx>`, `--no-gpu-refine`) | `auto` (default), `cpu`, `vulkan`, `opencl` | `auto` uses CPU for clips `< 30 s`, Vulkan → OpenCL → CPU for longer tracks / batch runs; `--gpu-refine` is ON by default; if `--no-gpu-refine` fails post-decode SNR check, warns on `stderr` and auto-falls back to `--gpu-refine` → `--backend cpu` |
| Batch & Scripting | `-r`, `-j N`, `--skip-existing`, `--keep-smaller`, `--in-place`, `--no-metadata`, `--force`, `--dry-run`, `--json` | `stdout` emits only audio (`-o -`) or JSON/NDJSON; logs go to `stderr` | Exit codes: `0` ok, `2` bad args/format/recompression guard, `3` infeasible/RDO fail, `4` I/O or signal, `5` partial batch |

**I/O Contract:** Natively supports 16/24-bit mono/stereo FLAC, WAV, and AIFF at 44.1 / 48 / 96 kHz (unsupported formats such as ALAC, WavPack, 32-bit float, >2ch, or 192 kHz exit `2` with a ready-to-copy `ffmpeg` pipe command). Writes atomically via `<name>.flac.flatflac.tmp`, verifies via `flac -s -t` by default (`--verify`), cleans temp files on `SIGINT`/`SIGTERM`, copies FLAC metadata/cover art while writing `ENCODER` / `ENCODER_ORIG`, and blocks accidental recompression of prior FlatFLAC/lossyWAV files (matching `ENCODER` tag or frame-varying `wasted_bits > 0`; constant-padded 16-in-24/20-in-24 lossless masters are never flagged) unless `--force` is passed.

---

## Method & Hybrid GPU Acceleration

1. **Integer Lattice Quantization (C + Rust, 0 parameters)**: Maps each 2,048-sample frame onto a power-of-two (`2^s`) integer lattice, switching per frame between independent L/R and exact integer Mid-Side lifting (with overflow fallback to L/R). No psychoacoustic noise shaping.
2. **R-D Table Estimation (CPU or Vulkan/OpenCL GPU)**:
   - `--backend cpu`: Cross-probe `(frame_idx, k)` packet cache + Rust-only MSE secant calibration + direct-λ in-memory SNR solver (`~9` real `libFLAC -8` passes; bit-exact cross-platform reproducibility `max_abs_diff = 0`).
   - `--backend vulkan` / `opencl`: 1 GPU dispatch computes exact 64-bit integer MSE (`0.000e+00` drift vs. Rust, zero FP64) and `min(LPC-8, FIXED-2, FIXED-3, verbatim)` Rice bit estimates across all `(frame, k)` candidates; default `--gpu-refine` applies affine calibration + sparse top-3 `libFLAC -8` boundary refinement (`0.00%–0.04%` bitrate delta vs. CPU, reusing cached packets with zero extra re-encode pass; pass `--no-gpu-refine` for raw `67–82× RT` single-pass mode with automatic fallback to `--gpu-refine` → `--backend cpu` if post-decode SNR verification fails).
3. **Whole-Track Lagrangian Allocation (α = 0.8)** + **Near-Lossless Low-Shift Rescue** (`k = 2`) for wide-dynamic solo piano.

*(See [docs/CLI_SPEC_v1.1.md](docs/CLI_SPEC_v1.1.md) and [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md) for ablations, FSLAC comparison, ALAC boundary tests, and discontinued neural iterations.)*

---

## Benchmarks

*All numbers below are objective metrics; no listening-test claim is made yet.*

### 1. Unseen 6-Track Masters vs. WavPack Hybrid & lossyWAV
Evaluated on 6 locked stereo masters (4×24-bit + 2×16-bit, 44.1/48 kHz; common-overlap PCHIP BD-Rate with zero extrapolation; negative = FlatFLAC uses less bitrate):

| Baseline | 0–20 kHz In-band | Full SNR | SegSNR | P10 | P01 | HF LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs. lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

- **Why HF LSD is higher (`+16.79%` / `+18.25%`)**: **Not** high-frequency roll-off or low-pass filtering. HF LSD is a log-ratio error metric (lower is better) that weights near-silent troughs similarly to loud bins; **95.84%** of the net gap vs. WavPack originates in **12–20 kHz bins below −80 dB**, where flat quantization noise raises the log ratio (on the research 6-track public 24-bit/96 kHz panel, HF LSD reverses to **−7.29%** vs. WavPack; [decomposition plot](docs/assets/joint.png)). For a direct ear check, see the [Open ABX Test](https://2080tismqz.github.io/FlatFLAC/).

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="Unseen 6-track 0-20 kHz SNR vs actual file bitrate" width="90%" />
</p>

### 2. Whole-Track vs. Local Chunk Allocation
On a 24-bit/48 kHz vocal track at 440 kbps, whole-track allocation gains **+8.83 dB** full-band SNR (`52.59` vs. `43.76 dB`) over 5.46 s chunk-budgeted allocation under identical `libFLAC -8`, L/R+M/S candidates, and α = 0.8 (and **+9.32 dB** over the earlier L/R-only `libFLAC -5` chunk-fixed baseline at `43.27 dB`):

<p align="center">
  <img src="docs/assets/allocation.png" alt="Whole-track vs chunk-budgeted rate and SNR profile" width="86%" />
</p>

### 3. Throughput & Private-Library Summary (`--snr 55`, CPU vs. Vulkan GPU on Quadro P2000)
Across 4 full-length tracks (23 min total, 16/24-bit):

| Track (`--snr 55`, Private Audio Excluded) | Spec | Untagged `FLAC -8` (`block 4096`) | v1.0 CPU | v1.1.1 CPU (`kbps`) | **v1.1.1 Vulkan + Refine** (`kbps`, Δ vs CPU) |
|---|---|---:|---:|---:|---:|
| Beethoven *Pathétique* Mvt. 1 (Piano) | 16b / 44.1k | 461.1 kbps | 4.0× RT | 29.5× RT (`266.1k`) | **56.0× RT** (`266.2k`, **`+0.04%`**) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1 kbps | 4.9× RT | 35.7× RT (`401.3k`) | **52.2× RT** (`401.3k`, **`0.00%`**) |
| tayori — 方舟 | 24b / 48k | 1,799.2 kbps | 4.0× RT | 31.1× RT (`511.1k`) | **43.9× RT** (`511.1k`, **`0.00%`**) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4 kbps | 4.7× RT | 37.8× RT (`439.0k`) | **54.7× RT** (`439.0k`, **`0.00%`**) |

*(Comparison baseline is `FlatFLAC (block 2048)` vs. `untagged libFLAC -8 (block 4096)`. All 4 `v1.1.1` Vulkan + Refine runs hit `55.000–55.001 dB` SNR and pass `flac -t`; OpenCL + Refine matches identical bitrates. Passing `--no-gpu-refine` runs at **`66.7–81.8× RT`** with `+0.47%–+2.05%` bitrate delta, automatically falling back to `--gpu-refine` → `--backend cpu` if post-decode `float64` SNR check fails.)*

Full 22-track private CLI benchmark (mean **459.3 kbps** vs. **1,403.6 kbps** untagged `libFLAC -8 (block 4096)` = **−67.3%**, range **42.3%–78.4%**, `22/22` `flac -t` pass, `0` new clips; note that `auto55_rt` in the CSV records the `v1.0.0` baseline speed, whereas the 4-track table above reflects `v1.1.1` CPU/GPU throughput; no private audio in repo): [benchmarks/private_benchmark.csv](https://github.com/2080Tismqz/FlatFLAC/blob/v1.2.0/benchmarks/private_benchmark.csv).

At 55 dB the 22-track mean of individual size reductions is **64.70%** against untagged FLAC -8 at the same 2048 block size and **64.65%** against 4096. The 67.3% figure uses the ratio of mean bitrates. [CSV](https://github.com/2080Tismqz/FlatFLAC/blob/v1.2.0/benchmarks/block_size.csv)

---

## Open ABX Listening Demo

Open community listening & blind-test demonstration on 6 public **EBU SQAM** clips (native Web Audio FLAC decoding, click-free A/B/X switching; current community sample size does not constitute a formal statistical conclusion): **https://2080tismqz.github.io/FlatFLAC/**  
Records discrimination (`X = A/B`, binomial *p*-value) and preference separately; submitting opens a pre-filled GitHub Issue automatically validated and aggregated by GitHub Actions.

---

## Limitations

- **Scope**: Built for 400–600 kbps archival/portable audio inside standard FLAC; not a replacement for Opus at 128–256 kbps where FLAC playback compatibility is unnecessary.
- **FLAC-specific (no ALAC port)**: Relies on FLAC's native per-subframe `wasted_bits` bit-shift; standard ALAC lacks this field, so `2^s` lattice quantization increases ALAC file size ([ALAC empirical analysis](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)).
- **Sample rates (`1.2.0`)**: 44.1, 48 and 96 kHz mono/stereo 16/24-bit WAV/FLAC/AIFF natively.

---

## Build from Source & License

```sh
# Windows x64 portable bundle (requires Python 3.12, Rust, ziglang, libFLAC.dll, flac.exe; no Vulkan SDK)
python cli/windows.py

# Debian 12 amd64 .deb package (requires gcc, rustc, python3, libflac12, flac; no Vulkan SDK)
sh cli/debian.sh

# Lightweight synthetic regression suite (no private audio required)
python -m unittest discover -s tests -v
```

`--backend cpu` cross-platform Windows (`libFLAC 1.5.0`) ↔ Debian (`libflac12 1.4.2`) decoded PCM parity verified (`max_abs_diff = 0`).  
Source code is licensed under the [Apache License 2.0](LICENSE). Third-party EBU Tech 3253 (SQAM) test clips under [docs/audio/](docs/audio/README.md) are excluded from the Apache-2.0 license and included solely for non-commercial codec evaluation and ABX demonstration (see [NOTICE](NOTICE)).
