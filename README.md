<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <strong>English</strong> | <a href="README.zh-CN.md">简体中文</a> | <a href="README.ja.md">日本語</a><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1"><strong>v1.4.1 Native C11 CLI + Standalone GUI</strong></a> · Windows x64 / Linux x86_64
</p>

<br clear="left"/>

FlatFLAC is a lossy PCM preprocessor that outputs standard FLAC (RFC 9639) files playable on any existing FLAC decoder. Typical bitrates are 400-600 kbps (~50-70% smaller than lossless FLAC), with deterministic per-sample error bounds, flat quantization (no noise shaping), optional reversible DualStream (`.flatflacc`), and native C11 AVX2 / Vulkan / OpenCL backends.

> Output is lossy by default. Keep original lossless files, or use `--dualstream` and keep both `.flac` and `.flatflacc`.

[Releases (v1.4.1)](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1) · [Open ABX Demo](https://2080tismqz.github.io/FlatFLAC/) · [GUI Guide](cli/GUI.md) · [CLI Spec](docs/CLI_SPEC_v1.4.md) · [DualStream Spec](docs/DUALSTREAM_FORMAT.md) · [Design Notes](docs/DESIGN_NOTES.md) · [Changelog](CHANGELOG.md)

---

## Install

Download from [GitHub Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1):

| Platform | Package | Size | Notes |
|---|---|---:|---|
| Windows x64 (GUI + CLI) | `flatflac-1.4.1-win64-standalone.zip` | 22.9 MiB | Self-contained (`FlatFLAC-GUI.exe` + `flatflac.exe`), no Python/Qt needed |
| Windows x64 (CLI only) | `flatflac-1.4.1-win64-cli.zip` | 0.4 MiB | Native `flatflac.exe` + `libFLAC.dll` |
| Debian / Ubuntu (GUI + CLI) | `flatflac-desktop_1.4.1-1_amd64.deb` | 0.17 MiB | `sudo apt install ./flatflac-desktop_1.4.1-1_amd64.deb` |
| Debian / Ubuntu (CLI only) | `flatflac_1.4.1-1_amd64.deb` | 0.14 MiB | Headless server build; zero X11/Qt/Vulkan hard dependencies |
| Generic Linux (x86_64) | `flatflac-1.4.1-linux-amd64.tar.gz` | 0.17 MiB | Portable binary (glibc 2.28+, system `libFLAC`) |

**Requirements:** `x86-64-v3` CPU (AVX2 + FMA3 + BMI2). GPU acceleration loads Vulkan 1.1 or OpenCL 1.2 dynamically at runtime; no GPU SDK is needed.

---

## Desktop GUI

![FlatFLAC 1.4.1 GUI](docs/gui.png)

**DualStream safety.** Encoding verifies the main audio and the correction data. Keep both files to restore the original PCM. Existing pairs are protected even with `--force`. Use a new output name or `--skip-existing`. The GUI numbers both names together.

- **Queue & size diff:** Drag-and-drop files or folders to see per-track and total before/after sizes. Hover over sizes for exact bytes, or over bitrates for the core budget and headroom.
- **Safe exports:** Defaults to `flatflac_output` with numbered collision preview before starting. Double-click any row to reveal its source file; click **Open Output** to jump to the destination.
- **Presets & hardware:** One-click quality modes (`50 / 55 / 60 dB`, custom SNR, or bitrate cap), **Compat (2048)** toggle for older players, and `Auto / CPU / GPU (Vulkan / OpenCL)` device selection by name.
- **DualStream tab:** Optional `.flatflacc` sidecars with CRC-32/SHA-256/MD5 verification and one-click lossless restore (tagged FLAC or WAV).
- **Built-in Analyze tab:** Drop an encoded file and its lossless reference to run fast in-process decode, distortion, clipping, and error-bound verification.

---

## CLI Quick Start

```sh
# 1. Single file (default: 55 dB balanced, copies tags/cover/SEEKTABLE, verifies MD5 + bounds)
flatflac input.flac -o output.flac --auto balanced --verify

# 2. Compatibility mode (strict fixed 2048-sample frames for older car stereos / DAPs / Android)
flatflac input.flac -o output.flac --auto balanced --compat --verify

# 3. Recursive folder batch with 4 concurrent jobs and safety guards
flatflac music_in/ -o music_out/ -r -j 4 --auto balanced --skip-existing --keep-smaller

# 4. Pipe from FFmpeg (buffers full track in memory/temp for whole-track allocation)
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# 5. Standalone distortion & compliance audit (~9–15 ms AVX2 compute)
flatflac output.flac --analyze input.flac --json

# 6. DualStream reversible archive (.flac + .flatflacc with CRC-32 + SHA-256 + MD5 checks)
flatflac input.flac -o song.flac --auto balanced --dualstream --verify
flatflac --verify-pair song.flac --json
flatflac --restore song.flac -o restored.flac   # or -o restored.wav
```

### Core Options

| Flag | Default | What it does |
|---|---|---|
| `--auto <preset>` | `balanced` | Target whole-track SNR: `compact` (50 dB), `balanced` (55 dB), `quality` (60 dB) |
| `--snr <dB>` | — | Custom whole-track SNR floor (10–130 dB; actual SNR may be slightly higher) |
| `--bitrate <kbps>` | — | Core audio bitrate ceiling in decimal kbps (`> 32`; mutually exclusive with `--auto`/`--snr`) |
| `--max-bitrate <kbps>` | — | Bitrate cap paired with `--auto` or `--snr` (cap takes priority) |
| `--compat` | off | Fixed 2048-sample frames (`blocking_strategy=0`) for players that reject variable blocks |
| `--backend <mode>` | `auto` | `auto`, `cpu`, `vulkan`, or `opencl` (`auto` runs CPU for clips `< 15 s`, then tries Vulkan → OpenCL → CPU) |
| `--device <idx>` / `--list-devices` | `0` | Select GPU device index or print detected CPU/GPU hardware as JSON |
| `-r`, `-j <N>`, `-w <N>` | `1`, up to `8` | Recursive folder mode, concurrent file jobs, and total shared CPU worker budget |
| `--verify` / `--analyze <ref>` | off | In-process `libFLAC` CRC+MD5 decode + multi-threaded AVX2 distortion/clip/bound check |
| `--dualstream`, `--correction <path>` | off | Emit standard `.flac` (byte-identical) + reversible `.flatflacc` sidecar with CRC-32 + SHA-256 + MD5 |
| `--verify-pair <main>`, `--restore <main>` | — | Verify `.flac` + `.flatflacc` digests and restore bit-exact lossless `.flac` (inherits tags/art) or `.wav` |
| `--skip-existing`, `--keep-smaller`, `--in-place`, `-f`/`--force`, `--dry-run` | off | Batch safety switches (`--keep-smaller` keeps original FLAC byte-exact if encode isn't smaller) |
| `--no-metadata`, `--no-encoder-tag`, `--json`, `-q` | off | Metadata stripping, machine-readable JSON/NDJSON on `stdout` (logs go to `stderr`) |

### I/O & Safety Guarantees

- **Supported inputs:** 16/24-bit mono/stereo FLAC, WAV, and AIFF at 44.1 / 48 / 96 kHz (unsupported formats exit `2` with a ready-to-copy `ffmpeg` pipe command; benign trailing ID3v1/APEv2 tags on FLAC inputs are ignored safely).
- **Atomic writes & metadata:** Writes to `<name>.flac.flatflac.tmp` and renames atomically (cleans up on `SIGINT`/`SIGTERM`). Copies tags, ReplayGain, cover art, cuesheets, and rebuilds `SEEKTABLE` while recording `ENCODER` / `ENCODER_ORIG`.
- **Recompression guard:** Refuses to re-encode prior FlatFLAC or lossyWAV files unless `--force` is passed (zero-padded 16-in-24 / 20-in-24 lossless masters are never falsely blocked).
- **Byte budget scope:** `--bitrate` and `--max-bitrate` strictly cap the 42-byte FLAC header plus all audio frames (`core_bytes` vs. `budget_bytes` in `--json`); metadata, cover art, and `SEEKTABLE` are added separately.
- **Exit codes:** `0` ok · `2` bad args / unsupported input / recompression guard · `3` encode or verify failure · `4` I/O or signal interrupt · `5` partial batch failure.

---

## How It Works

1. **Whole-track bit allocation:** Buffers the track and distributes bits globally using power-weighted distortion, keeping quiet passages clean while enforcing a deterministic per-sample error bound with zero new clipping.
2. **Checkerboard stereo quantization:** Rounds stereo pairs in sum/difference space so FLAC's Mid/Side mode and per-subframe `wasted_bits` trailing-zero stripping align cleanly instead of clashing on shared parity bits.
3. **Standard FLAC framing & refinement:** Searches RFC 9639 Streamable Subset block sizes (512–4608 samples, or fixed 2048 with `--compat`), applies multi-window selection and bounded residual refinement, and checks final encoded frame sizes against the budget before writing.
4. **Hybrid CPU/GPU screening:** On tracks `>= 15 s`, embedded Vulkan 1.1 or OpenCL 1.2 kernels accelerate candidate screening; final packet sizing, refinement, and MD5 verification always run on CPU `libFLAC`. Use `--backend cpu --equal-screen` for wider `±3` reproducible research runs.

For full algorithmic details, DualStream residual design, ablations, and JSON fields, see [docs/CLI_SPEC_v1.4.md](docs/CLI_SPEC_v1.4.md), [docs/DUALSTREAM_FORMAT.md](docs/DUALSTREAM_FORMAT.md), and [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md).

---

## Benchmarks

Measured with `0` core-budget overruns, `0` new clips, `0` error-bound violations, and 100% `flac -t` pass.

### 1. Public Audio Benchmarks (18 Excerpts + 10 Full-Length Tracks)

Tested on public audio: 18 excerpts (12 EBU SQAM 16b/44.1k, 2 Open Goldberg 24b/96k, 4 Live Music Archive 24b/96k) and 10 full-length tracks (40.2 min: 5 MUSDB18-HQ 16b/44.1k + 5 Live 24/96) against single-pass WavPack Hybrid (`-h -x`) and lossyWAV + FLAC -8, both unshaped (`-s0`, `-s o`) and shaped. Values are track-mean common-overlap BD-Rate (negative = FlatFLAC uses less bitrate; `[n]` marks partial overlap; [external CSV](benchmarks/public_external_v140.csv), [internal CSV](benchmarks/public_internal_v140.csv)):

| Corpus | Baseline | Weighted | 0–20 kHz IB | Weak P10 | 4–20 kHz LSD |
|---|---|---:|---:|---:|---:|
| **18 excerpts** *(n=17)* | WavPack, unshaped (`-s0`) | **−13.00%** | **−7.67%** | **−15.84%** | **−0.25%** |
| **18 excerpts** *(n=17)* | WavPack, shaped (`--use-dns`) | **−17.17%** | **−15.06%** | **−19.66%** | +1.74% |
| **18 excerpts** *(n=17)* | lossyWAV, unshaped (`-s o`) | **−18.41%** | **−15.04%** | **−21.43%** | **−6.18%** |
| **18 excerpts** *(n=17)* | lossyWAV, shaped | **−25.77%** | **−25.38%** | **−28.19%** | +1.19% |
| **5 MUSDB18-HQ** *(16b/44.1k)* | WavPack, unshaped (`-s0`) | **−7.29%** | **−5.56%** | **−10.47%** | +4.49% |
| **5 MUSDB18-HQ** *(16b/44.1k)* | WavPack, shaped (`--use-dns`) | **−10.95%** | **−10.27%** | **−13.77%** | +12.42% |
| **5 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV, unshaped (`-s o`) | **−21.28%** | **−20.92%** | **−26.18%** | **−7.45%** |
| **5 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV, shaped | **−27.74%** | **−28.28%** | **−31.92%** | **−0.89%** |
| **5 Live 24/96** | WavPack, unshaped (`-s0`) | **−7.67%** | +0.68% | **−12.65%** | +1.45% |
| **5 Live 24/96** | WavPack, shaped (`--use-dns`) | **−13.72%** | +4.05% | **−18.36%** | **−0.25%** |
| **5 Live 24/96** | lossyWAV, unshaped (`-s o`) | **−22.69%** `[4]` | **−8.59%** `[4]` | **−22.84%** `[2]` | **−7.31%** `[5]` |
| **5 Live 24/96** | lossyWAV, shaped | **−28.82%** `[2]` | **−21.55%** `[4]` | **−26.97%** `[1]` | +9.42% `[5]` |

<p align="center">
  <img src="docs/assets/benchmarks_v140.png" alt="FlatFLAC v1.4.0 MUSDB18-HQ rate-distortion and local SNR profile" width="96%" />
</p>

- On live 24-bit/96 kHz recordings with long quiet ambience and speech, whole-track power weighting allocates more bits to quiet sections (`-12.65%` to `-18.36%` P10) at `+0.68%` / `+4.05%` unweighted IB bitrate vs. WavPack. Against shaped WavPack on MUSDB18-HQ (`+12.42%` 4-20 kHz LSD), 99.4% of the net LSD difference on the 12 SQAM clips at 60% budget comes from bins below `-80 dBFS`.
- Component breakdown vs. fixed-2048 square grid: checkerboard stereo quantization saves `-0.86%` weighted bitrate on both sets (and `+0.09%` / `0.00%` when side modes are disabled). Full `--compat` saves `-1.59%` / `-0.93%`; variable-block saves `-3.11%` / `-1.67%`.
- CPU throughput on the 10 full-length public tracks: median 23.7x RT (default `±1` variable-block), 44.0x RT (`--compat` fixed-2048), 10.4x RT (`--equal-screen`).

### 2. Local Throughput (`--snr 55`), Library Savings & DualStream

- **Test machine:** Intel Xeon E-2176M @ 2.70 GHz (6C/12T), 48 GB DDR4-2667, NVIDIA Quadro P2000 Max-Q (4 GB, Driver 582.99), Windows 11 LTSC 24H2 (Build 26100.10251). Speed varies with CPU, GPU, memory bandwidth, and driver.
- **4 full-length tracks (`--snr 55 --verify`, 23 min total, encode RT and output kbps; [CSV](benchmarks/throughput4_v140.csv)):**

| Track | Format | Lossless `FLAC -8` | CPU AVX2 | Vulkan | OpenCL | `--compat` (VK / CPU) |
|---|---|---:|---:|---:|---:|---:|
| Beethoven *Pathétique* Mvt. 1 | 16b / 44.1k | 461.1k | 24.5× (`256.2k`) | **34.6× (`256.1k`)** | 32.6× (`256.1k`) | **39.2×** / 37.0× (`260.9k`) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 43.8× (`396.4k`) | **44.9× (`396.4k`)** | 42.4× (`396.4k`) | 76.6× / **83.2×** (`399.9k`) |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 38.0× (`506.7k`) | **44.2× (`506.2k`)** | 41.3× (`506.2k`) | 76.5× / **82.7×** (`510.9k`) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 45.2× (`436.1k`) | **50.4× (`435.7k`)** | 42.3× (`435.7k`) | **79.2×** / 66.7× (`438.4k`) |

- **Standalone `--analyze`:** AVX2+FMA3 scoring takes 9.5-45.9 ms across the 4 tracks (0.45-1.41 s total including dual-file `libFLAC` decode).
- **22-track library (`--auto balanced`, 55 dB):** Mean bitrate drops from 1,403.6 kbps (`FLAC -8`, block 4096) to 454.2 kbps (`-67.6%` aggregate; `65.1%` per-track mean, range `44.4%-79.1%`; [CSV](benchmarks/private_benchmark.csv), [block-size check](benchmarks/block_size.csv)).
- **DualStream (`.flatflacc`, `--snr 55`):** Pair overhead vs. `FLAC -8` is `+0.76%` (16-in-24), `+2.3%-4.0%` (typical 44.1k/48k), and `+9.8%-13.9%` (quiet / 96k/24b). Verified restore runs at 61-176x RT (WAV) and 30-94x RT (FLAC) ([design notes](docs/DESIGN_NOTES.md#9-v141-mono-rail-certification--reversible-dualstream-flatflacc)).

---

## Open ABX Demo

Web Audio FLAC blind test on 6 public EBU SQAM clips: https://2080tismqz.github.io/FlatFLAC/

---

## Limitations

- **When to use Opus instead:** FlatFLAC targets 400–600 kbps where standard FLAC decoder compatibility matters. For 128–256 kbps streaming without FLAC constraints, use Opus.
- **FLAC-specific (no ALAC port):** Relies on FLAC's native `wasted_bits` shift; standard ALAC lacks this mechanism, so power-of-two quantization actually enlarges ALAC files ([analysis](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)).
- **Hardware & format scope:** Prebuilt x86_64 binaries require AVX2+FMA3+BMI2 (`x86-64-v3`) and natively accept 16/24-bit mono/stereo PCM at 44.1 / 48 / 96 kHz.

---

## Build & Test

```sh
# Linux x86_64 native build (requires gcc/clang and runtime libflac; no Vulkan/OpenCL SDK)
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 packaging (Python 3.12, ziglang, PyQt6, PyInstaller; set FLATFLAC_DLL)
python src/native/build_all.py

# Regression tests
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python tests/test_dualstream.py
```

## License

Code is licensed under the [Apache License 2.0](LICENSE). Third-party EBU Tech 3253 (SQAM) clips in [docs/audio/](docs/audio/README.md) are excluded from Apache-2.0 and included solely for non-commercial evaluation and ABX demonstration (see [NOTICE](NOTICE)).
