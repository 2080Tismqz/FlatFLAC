<div align="center">

# FlatFLAC

**Shrink your FLAC files by 40–75% without changing the decoder.**  
*Pure integer math · Whole-track rate/SNR control · 100% standard `.flac` playback*

**English** | [简体中文](README.zh-CN.md) | [日本語](README.ja.md)

🎧 **[Try the Live Open ABX Blind Test (GitHub Pages)](https://2080tismqz.github.io/FlatFLAC/)** · 📦 **[Download v1.0.0 Releases (Win64 / Debian)](https://github.com/2080Tismqz/FlatFLAC/releases)**

</div>

---

## What is FlatFLAC?

Ever wanted your 24-bit / 16-bit lossless library to take less space—say ~440–520 kbps—while still playing natively as an ordinary `.flac` file on every phone, DAP, browser, and car stereo, with **zero custom decoder, zero sidecar file, and zero psychoacoustic coloration**?

That's what **FlatFLAC** (`flatflac`) does.

Before handing stereo PCM to standard `libFLAC -8`, FlatFLAC quantizes each 2,048-sample frame onto a clean power-of-two integer lattice (switching between independent L/R and exact integer Mid-Side lifting), measures the **real FLAC frame bytes**, and allocates a single whole-track budget across the entire song. Quiet passages don't waste bits; loud, dense passages get the precision they need.

---

## Quick Start

Grab a prebuilt binary from [Releases](https://github.com/2080Tismqz/FlatFLAC/releases):
- **Windows x64**: unzip `flatflac-1.0.0-win64.zip` and run `flatflac.exe` (no Python or GPU needed).
- **Debian 12 (amd64)**: `sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
# 1. Fixed whole-file average bitrate ceiling (decimal kbps)
flatflac song.flac out.flac --bitrate 440

# 2. Target a whole-track full-band SNR floor (dB)
flatflac song.wav out.flac --snr 55

# 3. Auto presets (compact = 45 dB, balanced = 55 dB, quality = 65 dB)
flatflac song.flac out.flac --auto balanced --json
```

> **Good to know:** FlatFLAC is **lossy preprocessing** stored inside a standard FLAC container (verified with `flac -t` before saving). If lossless already fits your budget—or if the input is silence—it falls back to bit-exact lossless automatically. In `v1.0.0`, tags and cover art are not copied yet.

---

## Try It With Your Own Ears (Open ABX Test)

Objective numbers only tell half the story. We built a static, click-free **Web Audio ABX blind test** using **open EBU SQAM clips** (violin, castanets, glockenspiel, piano, female speech, pop mix):

👉 **[https://2080tismqz.github.io/FlatFLAC/](https://2080tismqz.github.io/FlatFLAC/)**

- Plays standard `.flac` files directly in your browser with sample-accurate A/B/X switching.
- Records **discrimination** ("Which one is X?") and **preference** separately, with real-time binomial *p*-values.
- When you're done, click **Submit Result via GitHub Issue** — a GitHub Action automatically validates and aggregates community results back onto the page.

---

## How We Went from Neural Networks to Zero-Weight Pure Math

Honestly, this project started out as a deep learning experiment. We genuinely expected a neural network to win. Instead, our measurements—and our own ears—pushed us through four iterations until the neural parameter count hit **zero**:

1. **Gen 1 — Unrolled PGD Neural Net (~100k params):** Trained a waveform network on a 4 GB GPU to nudge PCM samples toward smaller Rice residuals. It worked on paper, then lost head-to-head against a simple analytical quantizer.
2. **Gen 2 — Neural Bark Psychoacoustic Shaping (5,649 params):** We tried shaping quantization noise using Bark masking curves to make high frequencies look great on paper. One quick AB listening test exposed it immediately: vocal air sounded dull and instruments lost punch. Spectrum forensics confirmed the **Bode waterbed effect**—suppressing inaudible 16–20 kHz noise dumped **+3.7 to +4.9 dB** of extra noise right into 20 Hz–4 kHz where human ears are most sensitive. The moment we threw out Bark and noise-shaping filters altogether ("flat" quantization), it sounded cleaner *and* started beating WavPack Hybrid.
3. **Gen 3 — Tiny Neural Candidate Ranker (2,500 params):** We tried using a tiny MLP purely to shortlist which lattice shifts to test. On unseen multi-genre tracks, it needed the exact same ~11 `libFLAC` passes as a 2-line analytical formula, while losing `-0.007 dB` SNR on average (and `-0.44 dB` on solo piano). So we cut the neural net from the main path completely.
4. **Gen 4 — FlatFLAC v1.0 (0 parameters, C + Rust):** Pure deterministic integer math, L/R + exact integer Mid-Side lifting, packet caching, whole-track Lagrangian allocation, and near-lossless low-shift rescue (which fixed a boundary gap on wide-dynamic solo piano and jumped Beethoven's *Pathétique* at 440 kbps from `51.86 dB` to **`75.25 dB`** SNR!).

No PyTorch. No GPU. No overfitting. Just clean C/Rust math running at **20–26× realtime** on CPU.

---

## Benchmarks & Charts

### 1. Unseen 6-Track Rate–Distortion vs. WavPack Hybrid & lossyWAV
Evaluated on 6 locked, untouched stereo masters (4×24-bit + 2×16-bit, 44.1/48 kHz, common-overlap PCHIP BD-Rate with zero extrapolation; negative = FlatFLAC saves bitrate):

| Comparison | 0–20 kHz In-band | Full SNR | SegSNR | P10 | P01 | HF LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs. lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="Unseen 6-track 0-20 kHz SNR vs actual file bitrate" width="92%" />
</p>

### 2. Why It Works (Whole-Track Allocation & Integer Mid-Side)
Allowing a single file budget to shift bytes from easy passages to dense passages is a huge part of the win—on a 24-bit/48 kHz vocal track, whole-track allocation gained **+9.32 dB** over chunk-fixed flat quantization at the exact same file size:

<p align="center">
  <img src="docs/assets/allocation.png" alt="Whole-track vs local chunk budget allocation" width="88%" />
</p>

Adding exact integer Mid-Side lattice candidates consistently boosts P10 and in-band SNR across public EBU SQAM and Hi-Res recordings, while power exponent $\alpha = 0.8$ balances full-band SNR against quiet-passage tail protection:

<p align="center">
  <img src="docs/assets/ms.png" alt="Mid-Side integer lattice ablation" width="88%" />
</p>

<p align="center">
  <img src="docs/assets/alpha.png" alt="Power weight exponent alpha sweep" width="88%" />
</p>

### 3. Honest Weak Spot: Why Is HF LSD Higher Than WavPack?
We didn't hide the `+18%` HF LSD gap vs. WavPack—we decomposed it bin-by-bin. **95.84%** of the net gap sits in **12–20 kHz bins below −80 dB** (where the original music barely has signal, so flat white quantization noise inflates log-ratio distance even when total 16–20 kHz error energy is *lower* than WavPack):

<p align="center">
  <img src="docs/assets/joint.png" alt="2D signed contribution to HF LSD gap" width="84%" />
</p>

---

## Private-Library CLI Results (22 Full Tracks)

To test real-world music across J-pop, rock, EDM, vocaloid, orchestral, and solo classical piano, we ran the standalone `flatflac.exe` (`v1.0.0`) on **22 distinct private recordings** (`--bitrate 440` and `--auto balanced` = 55 dB SNR floor). All temporary encoded files were deleted immediately after scoring, and **no private audio is included in this repository**. Full CSV: [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv).

- **Fixed `--bitrate 440`**: 22/22 passed `flac -t`, `0` new full-scale clipping samples, median speed **`22.0×` realtime** (`14.5×–26.2×`).
- **Auto `--auto balanced` (55 dB)**: 22/22 landed right on **`55.00–55.08 dB`**, averaging **`459.4 kbps`** vs. **`1,448 kbps`** original (~68% smaller), automatically scaling from `253 kbps` on solo piano up to `630 kbps` on extreme 24-bit/48 kHz rhythm-game EDM.

| # | Track (Private Audio Excluded) | Spec | Orig kbps | `--bitrate 440` SNR (Speed) | `--auto balanced` (55 dB) Rate |
|---|---|---|---:|---:|---:|
| 01 | YOASOBI — 群青 | 24b / 48k | 1884 | 47.38 dB (18.7×) | **539.3 kbps** (55.02 dB) |
| 02 | milet & Aimer & 幾田りら — おもかげ | 24b / 44.1k | 1654 | 51.98 dB (23.6×) | **479.7 kbps** (55.00 dB) |
| 03 | 万能青年旅店 — 泥河 | 24b / 48k | 1789 | 50.57 dB (21.2×) | **505.6 kbps** (55.06 dB) |
| 04 | RADWIMPS — グランドエスケープ | 24b / 44.1k | 1591 | 54.25 dB (23.9×) | **448.8 kbps** (55.02 dB) |
| 05 | Eminence — 彼女と彼女の猫 (Piano) | 24b / 44.1k | 1176 | 73.81 dB (14.5×) | **252.9 kbps** (55.08 dB) |
| 07 | 25時、ナイトコードで。 — ド屑 | 16b / 44.1k | 864 | 60.36 dB (24.0×) | **385.5 kbps** (55.03 dB) |
| 09 | 米津玄師 × DAOKO — 打上花火 | 24b / 48k | 1690 | 51.90 dB (20.6×) | **481.7 kbps** (55.06 dB) |
| 13 | G.E.M. 邓紫棋 — 光年之外 | 16b / 44.1k | 1447 | 56.51 dB (24.2×) | **423.2 kbps** (55.03 dB) |
| 18 | 初音ミク — 初音ミクの消失 | 16b / 44.1k | 1016 | 49.43 dB (24.8×) | **514.4 kbps** (55.02 dB) |
| 19 | sasakure.UK — the EmpErroR | 24b / 48k | 1900 | 41.65 dB (22.2×) | **630.4 kbps** (55.00 dB) |
| 21 | Eminence — 想い出は遠くの日々 (Orch.) | 24b / 44.1k | 1173 | 73.23 dB (21.6×) | **257.1 kbps** (55.02 dB) |
| 22 | Maurizio Pollini — Beethoven *Pathétique* 1 | 16b / 44.1k | 505 | **75.25 dB** (24.1×, rescue) | **266.1 kbps** (55.00 dB) |

*(See all 22 tracks in [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv).)*

---

## Honest Limitations

- **Not a replacement for Opus at 128–256 kbps**: If you don't need FLAC playback compatibility and want tiny streaming files, use Opus. FlatFLAC is built for **400–600 kbps archival/portable listening inside standard FLAC** with 45–80 dB waveform fidelity (where Opus saturates around ~29 dB waveform SNR and forces 48 kHz resampling).
- **Supported formats in v1.0.0**: Stereo 16-bit and 24-bit PCM WAV/FLAC at 44.1 or 48 kHz only (mono and 96 kHz are rejected cleanly).
- **No metadata copy in v1.0.0**: Copy Vorbis tags/cover art separately with `metaflac` if needed.

---

## Building from Source & License

See `cli/windows.py` (Windows portable bundle via Rust + Zig CC) and `cli/debian.sh` (Debian `.deb` via GCC + `rustc`).  
Code is licensed under the [MIT License](LICENSE). Public ABX clips are sourced from EBU SQAM test material.
