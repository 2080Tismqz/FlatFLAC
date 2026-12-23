# FlatFLAC

**English** | [简体中文](README.zh-CN.md) | [日本語](README.ja.md)

Deterministic, zero-weight integer RDO preprocessor for standard `libFLAC -8`.  
Reduces stereo 16/24-bit FLAC file size by **42%–78%** vs. untagged `libFLAC -8` (mean **67.3%** across 22 tracks at 55 dB SNR) with **100% standard `.flac` playback**, whole-track bitrate or SNR control, and median **22.0× RT** (`14.5–26.2×`) CPU throughput.

- **Releases (Win64 ZIP / Debian 12 `.deb`)**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0
- **Live Open ABX Test (EBU SQAM)**: https://2080tismqz.github.io/FlatFLAC/
- **Design Notes & Negative Neural Results**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## Quick Start & CLI Contract

Download prebuilt binaries from [Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0):
- **Windows x64**: extract `flatflac-1.0.0-win64.zip` and run `flatflac.exe` (self-contained; no Python/GPU).
- **Debian 12 (amd64)**: `sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
flatflac input.flac output.flac --bitrate 440
flatflac input.wav  output.flac --snr 55
flatflac input.flac output.flac --auto balanced --json
```

| Flag | Meaning & Unit | Range / Presets | Fallback & Exit Behavior |
|---|---|---|---|
| `--bitrate` | Whole-file average ceiling in decimal kbps (includes FLAC container framing: `bytes <= round(kbps * 125 * frames / sr)`) | `> 0` (mutually exclusive with `--snr`/`--auto`) | Prefers lossless if within budget; exits `3` without writing a file if infeasible |
| `--snr` | Whole-track stereo full-band SNR floor in dB (`10 log10(sum(x^2) / sum((x-y)^2))`, `float64` verified on decoded stream) | `> 0` | Selects smallest valid file; exact lossless/silence reports `exact=true, snr_db=null` |
| `--auto` | Calibrated SNR-floor presets reusing `--snr` controller | `compact` (45 dB), `balanced` (55 dB), `quality` (65 dB) | Identical output to equivalent `--snr`; lossless auto-fallback |
| `--json` | Emit structured JSON metrics to `stdout` (human status logs go to `stderr`) | boolean (`--workers 1..4`, default `3`; optional `--trace`) | Exit codes: `0` ok, `2` bad args/format/path, `3` infeasible budget, `4` I/O or verify failure |

**I/O Contract:** Accepts non-empty stereo 16-bit or 24-bit PCM WAV/FLAC at 44.1 or 48 kHz only (mono, 96 kHz, existing output, or same input/output path exits `2`). Output is written to a same-directory temp file, verified with `flac -s -t`, and committed atomically. Lossless inputs already within budget and digital silence fall back to bit-exact lossless automatically. `v1.0.0` does not copy Vorbis tags, seek tables, or cover art.

---

## Method

1. **Integer Lattice Quantization (C + Rust, 0 parameters)**: Maps each 2,048-sample stereo frame onto a power-of-two (`2^s`) integer lattice, switching per frame between independent L/R and exact integer Mid-Side lifting (with overflow fallback to L/R). No psychoacoustic noise shaping or feedback filtering.
2. **Real `libFLAC -8` Metering**: Encodes candidate frames with standard `libFLAC -8` and caches `(frame_index, shift)` packets across rate/SNR probes.
3. **Whole-Track Lagrangian Allocation (α = 0.8)**: Solves a single file-wide rate–distortion budget across all frames, shifting bytes from quiet/simple passages to dense passages.
4. **Near-Lossless Low-Shift Rescue**: Runs one extra low-shift pass (`k = 2`) when candidate windows degenerate on wide-dynamic audio (e.g., solo piano), accepting it only if total bytes stay within budget and both global MSE and P01 tail SNR improve.

*(See [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md) for Mid-Side / α ablations, FSLAC comparison, and the 3 discontinued neural network iterations.)*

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

### 3. Private-Library CLI Summary (22 Full Tracks, Untagged `libFLAC -8` Baseline)
Standalone `flatflac.exe` (`v1.0.0`) across 22 private recordings (temporary encoded audio deleted after scoring; no private audio in this repo; full table in [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)):
- **`--bitrate 440`**: `22/22` passed `flac -t`, `0` new full-scale clips, median **22.0× RT** (`14.5–26.2×`, CPU).
- **`--auto balanced` (55 dB)**: `22/22` landed in `55.00–55.08 dB`, mean **459.3 kbps** vs. **1,403.6 kbps** untagged `libFLAC -8` (block 4096) — mean **67.3%** reduction (median **70.8%**, range **42.3%–78.4%**).

| Representative Track (Private Audio Excluded) | Spec | Untagged `FLAC -8` | `--bitrate 440` SNR (Speed) | `--auto balanced` (55 dB) |
|---|---|---:|---:|---:|
| Maurizio Pollini — Beethoven *Pathétique* Mvt. 1 (Piano) | 16b / 44.1k | 461.1 kbps | **75.25 dB** (24.1×, rescue) | **266.1 kbps** (−42.3%, 55.00 dB) |
| YOASOBI — 群青 (Pop) | 24b / 48k | 1,859.3 kbps | 47.38 dB (18.7×) | **539.3 kbps** (−71.0%, 55.02 dB) |
| sasakure.UK — the EmpErroR (Dense EDM) | 24b / 48k | 1,884.8 kbps | 41.65 dB (22.2×) | **630.4 kbps** (−66.6%, 55.00 dB) |

---

## Open ABX Listening Test

Browser-based blind ABX test on 6 open **EBU SQAM** clips (native Web Audio FLAC decoding, click-free A/B/X switching): **https://2080tismqz.github.io/FlatFLAC/**  
Records discrimination (`X = A/B`, binomial *p*-value) and preference separately; submitting opens a pre-filled `abx-result` GitHub Issue automatically validated and aggregated by GitHub Actions.

---

## Limitations

- **Scope**: Built for 400–600 kbps archival/portable audio inside standard FLAC; not a replacement for Opus at 128–256 kbps where FLAC playback compatibility is unnecessary.
- **FLAC-specific (no ALAC port)**: Relies on FLAC's native per-subframe `wasted_bits` bit-shift; standard ALAC lacks this field, so `2^s` lattice quantization increases ALAC file size ([ALAC empirical analysis](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)).
- **Format & Metadata (`v1.0.0`)**: Stereo 16/24-bit at 44.1/48 kHz WAV/FLAC only; copy Vorbis tags/artwork separately with `metaflac`.

---

## Build from Source & License

```sh
# Windows x64 portable bundle (requires Python 3.12, Rust toolchain, ziglang, libFLAC.dll, flac.exe)
python cli/windows.py

# Debian 12 amd64 .deb package (requires gcc, rustc, python3, libflac12, flac)
sh cli/debian.sh
```

Cross-platform Windows (`libFLAC 1.5.0`) ↔ Debian (`libflac12 1.4.2`) decoded PCM parity verified (`max_abs_diff = 0`).  
Licensed under the [Apache License 2.0](LICENSE). Open ABX audio clips are sourced from EBU SQAM test material.
