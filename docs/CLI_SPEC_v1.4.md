# FlatFLAC 1.4.1 Native CLI Reference

**English** | [简体中文](CLI_SPEC_v1.4.zh-CN.md)

`flatflac` is a native C11 FLAC (RFC 9639) lossy PCM preprocessor. It outputs smaller standard FLAC files playable on any existing decoder, and optionally emits a `.flatflacc` correction sidecar (`--dualstream`) for bit-exact lossless restoration.

---

## 1. Command Synopsis

```sh
# 1) Single file (default: --auto balanced, 55 dB)
flatflac <input> -o <output.flac> [options]

# 2) Recursive folder batch with parallel jobs
flatflac <in_dir> -o <out_dir> -r [-j N] [-w M] [options]

# 3) Stdin / stdout piping (buffers full track for global allocation)
ffmpeg -i in.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - -o out.flac [options]
flatflac input.wav -o - [options] > out.flac

# 4) DualStream create, verify, and lossless restore
flatflac <input> -o <song.flac> --dualstream [options]
flatflac --verify-pair <song.flac> [--correction <song.flatflacc>] [--json]
flatflac --restore <song.flac> [--correction <song.flatflacc>] -o <out.flac|out.wav> [-f] [--json]

# 5) Standalone AVX2+FMA3 distortion & compliance audit
flatflac <encoded.flac> --analyze <reference.flac> [--json]

# 6) Query detected CPU / Vulkan / OpenCL devices
flatflac --list-devices
```

Native inputs: 16/24-bit mono/stereo FLAC, WAV, and AIFF at 44.1 / 48 / 96 kHz. Other containers/codecs (M4A, ALAC, APE, WV, DSD, etc.) can be piped via FFmpeg.

---

## 2. Complete CLI Options Reference

### 2.1 Quality & Bitrate Control (`--auto`, `--snr`, `--bitrate` are mutually exclusive)

| Option | Value / Default | Behavior |
|---|---|---|
| `--auto <preset>` | `compact` / `balanced` / `quality` (default `balanced`) | Whole-track SNR presets: `compact` = 50 dB, `balanced` = 55 dB, `quality` = 60 dB |
| `--snr <dB>` | `(10, 130]` | Whole-track SNR floor (ratio of total stereo signal energy to error energy; achieved SNR may be slightly higher) |
| `--bitrate <kbps>` | `(32, 10000]` | Core audio bitrate ceiling in decimal kbps (42-byte header + all FLAC frames; excludes tags, cover art, and SEEKTABLE) |
| `--max-bitrate <kbps>` | `(32, 10000]` | Bitrate cap paired with `--auto` or `--snr`; cap takes priority without re-running |
| `--compat` | off (alias `--fixed-blocksize`) | Fixed 2048-sample frames (`blocking_strategy=0`) for older car stereos, DAPs, or players rejecting variable blocks |
| `--equal-screen` | off | Widens candidate search radius from `±1` to `±3` and splits parity (use with `--backend cpu` for controlled comparisons) |
| `--no-joint` / `--no-cd` | off | Ablation flags: disable multi-window apodization / disable LPC-domain coordinate descent |

### 2.2 Hardware Acceleration & Threading

| Option | Value / Default | Behavior |
|---|---|---|
| `--backend <mode>` | `auto` / `cpu` / `vulkan` / `opencl` (default `auto`) | `auto` uses CPU for clips `< 15 s`, then tries Vulkan -> OpenCL -> CPU |
| `--device <idx>` | integer (default `0`) | GPU device index reported by `--list-devices` |
| `--list-devices` | — | Print detected CPU, Vulkan, and OpenCL devices as JSON and exit |
| `-w, --workers <N>` | `1..32` (default `min(cores, 8)`) | Total shared CPU worker thread budget across all concurrent files |
| `-j, --jobs <N>` | `1..32` (default `1`) | Concurrent files in folder batch mode; capped by `-w` and file count (`floor(workers / jobs)` threads per file) |

### 2.3 DualStream Reversible Sidecar (`.flatflacc`, off by default)

| Option | Value / Default | Behavior |
|---|---|---|
| `--dualstream` | off | Emit byte-identical main `.flac` plus sibling `.flatflacc` correction file; incompatible with `--in-place` and `-o -` |
| `--correction <path>` | `<main_stem>.flatflacc` | Explicit `.flatflacc` path (single-file mode only; rejected in directory batch mode) |
| `--verify-pair <main>` | main `.flac` path | Verify Header/Payload CRC-32, SHA-256, RFC 1321 MD5, exact length, and `int64` bounds; retagging main `.flac` stays valid |
| `--restore <main>` | main `.flac` path (requires `-o`) | Verify all digests and restore bit-exact lossless `.flac` (inherits tags/cover art/CUESHEET + rebuilt SEEKTABLE) or `.wav` |

### 2.4 Batch, I/O Safety & Auditing

| Option | Value / Default | Behavior |
|---|---|---|
| `-o, --output <path>` | required (unless `--in-place` / `--dry-run`) | Output file, output directory, or `-` for stdout |
| `-r, --recursive` | off | Recursively process input directory preserving folder tree (ignores `.flatflacc`) |
| `--in-place` | off | Atomically replace source file(s) (incompatible with `--dualstream`) |
| `--skip-existing` | off | Skip when target exists (exit `0`); in DualStream mode skips if either `.flac` or `.flatflacc` exists |
| `--keep-smaller` | off | Keep original FLAC byte-exact if output is not smaller (emits legal zero-residual `.flatflacc` when `--dualstream` is set) |
| `--verify` | off | In-process `libFLAC` CRC+MD5 decode + multi-threaded AVX2 distortion, clipping, and $T_{ijh}$ bound check |
| `--analyze <ref>` | reference audio path | Standalone multi-threaded AVX2+FMA3 audit of `<input>` against `<ref>` |
| `--dry-run` | off | Validate inputs and arguments without encoding or writing |
| `-f, --force` | off | Allow overwrite of single outputs or restore targets and bypass the recompression guard. DualStream creation never replaces either file |
| `--no-metadata` | off | Do not copy `VORBIS_COMMENT`, `PICTURE`, `CUESHEET`, or `APPLICATION` blocks |
| `--no-encoder-tag` | off | Do not write `ENCODER` tag (default records `ENCODER` and preserves prior value as `ENCODER_ORIG`) |

### 2.5 Logging, Diagnostics & Runtime Library

| Option | Behavior |
|---|---|
| `--json` | Emit JSON to `stdout` (NDJSON in batch mode); human logs go to `stderr` |
| `-q, --quiet` | Suppress non-error stderr output |
| `--no-progress` | Disable progress messages |
| `--libflac <path>` | Explicit path to `libFLAC.dll` / `libFLAC.so` |
| `--version` / `-h, --help` | Print version or help and exit |

---

## 3. Usage Examples

### 3.1 Single-File Encoding
```sh
# Default 55 dB balanced preset with full decode verification
flatflac song.flac -o song_55db.flac --auto balanced --verify

# 60 dB quality preset capped at 520 kbps core bitrate
flatflac song.flac -o song_q.flac --auto quality --max-bitrate 520 --verify

# Fixed 440 kbps core bitrate ceiling
flatflac song.wav -o song_440k.flac --bitrate 440 --verify --json

# Compatibility mode for legacy players (fixed 2048 blocks, blocking_strategy=0)
flatflac song.flac -o song_compat.flac --auto balanced --compat --verify
```

### 3.2 Recursive Batch Processing
```sh
# 4 parallel files sharing 8 CPU workers (2 per file), skip existing, keep smaller originals
flatflac ./Music_Lossless -o ./Music_Compact -r -j 4 -w 8 \
  --auto balanced --skip-existing --keep-smaller --verify

# Capture per-track NDJSON statistics
flatflac ./Album -o ./Album_Out -r -j 2 -w 8 --snr 55 --json > report.ndjson
```

### 3.3 Hardware Backend Selection
```sh
# List detected CPU/Vulkan/OpenCL devices
flatflac --list-devices

# Force Vulkan GPU device 0
flatflac song.flac -o out.flac --backend vulkan --device 0 --snr 55

# Force CPU AVX2 (add --equal-screen for wider ±3 search)
flatflac song.flac -o out.flac --backend cpu -w 8 --snr 55
```

### 3.4 Piping Non-Native Formats via FFmpeg
```sh
# Decode Apple Lossless (.m4a) via FFmpeg and pipe into FlatFLAC
ffmpeg -i master.m4a -c:a flac -ar 48000 -ac 2 -f flac - | \
  flatflac - -o master_flat.flac --auto balanced --max-bitrate 520 --verify
```

### 3.5 DualStream Reversible Archive (`.flac` + `.flatflacc`)
```sh
# 1) Create standard .flac + reversible .flatflacc (always refuses overwrite)
flatflac master.flac -o archive/song.flac --auto balanced --dualstream --verify

# 2) Verify pair integrity (auto-finds sibling song.flatflacc; checks CRC-32 + SHA-256 + MD5)
flatflac --verify-pair archive/song.flac --json

# 3) Verify with an explicit sidecar path
flatflac --verify-pair archive/song.flac --correction backup/song.flatflacc

# 4) Restore bit-exact lossless FLAC (inherits tags, cover art, cuesheet, and rebuilt SEEKTABLE)
flatflac --restore archive/song.flac -o restored/song_lossless.flac

# 5) Restore bit-exact uncompressed RIFF/WAVE WAV
flatflac --restore archive/song.flac -o restored/song_lossless.wav

# 6) Choose a new pair name. Only the restore destination may be overwritten here
flatflac master.flac -o archive/song-2.flac --dualstream
flatflac --restore archive/song.flac -o restored/song_lossless.flac -f

# 7) Batch DualStream directory archive (ignores existing .flatflacc files during scan)
flatflac ./Masters -o ./DualArchive -r -j 2 -w 8 --auto balanced --dualstream
```

### 3.6 Standalone Distortion Audit & Stream Verification
```sh
# Fast AVX2+FMA3 SNR, P01/P10, clip, and T_ijh audit
flatflac out.flac --analyze master.flac --json

# Official libFLAC syntax and MD5 check
flac -t out.flac
```

---

## 4. Exit Codes & JSON Fields

### Exit Codes
| Code | Meaning |
|---:|---|
| `0` | Success (including `--skip-existing` skips and `--dry-run`) |
| `2` | Invalid arguments, unsupported input, target exists without `-f`, or recompression guard triggered |
| `3` | Encode failure, infeasible budget, or `--verify` / `--verify-pair` / `--restore` failure |
| `4` | File I/O error, `libFLAC` load error, or signal interrupt |
| `5` | Partial batch failure (some files succeeded, some failed) |

### Key JSON Fields (`--json`)
- **Encode:** `status`, `input`, `output`, `mode`, `backend`, `sample_rate`, `bits`, `channels`, `duration_s`, `orig_bytes`, `out_bytes`, `core_bytes`, `budget_bytes`, `repair_excess_bytes`, `out_kbps`, `savings_pct`, `is_lossless`, `kept_original`, `capped_max_bitrate`, `compat_fixed`, `workers`, `encode_rt`, `total_rt`.
- **With `--verify`:** `verified`, `md5_ok`, `snr_db`, `seg_snr_db`, `p01_db`, `p10_db`, `worst512_db`, `weighted_d`, `new_clips`, `t_viol_samples`, `verify_ms`, `audit_ms`.
- **With `--dualstream`:** `dualstream`, `correction`, `corr_bytes`, `pair_bytes`, `pair_verified`, `is_zero_residual`, `max_abs_err`, `base_pcm_id`, `orig_pcm_id`, `base_pcm_md5`, `orig_pcm_md5`.
- **`--verify-pair` / `--restore`:** `mode`, `main`, `correction`, `base_match`, `base_md5_match`, `orig_match`, `orig_md5_match`, `base_pcm_id`, `orig_pcm_id`, `base_pcm_md5`, `orig_pcm_md5`, `error_code`; `--restore` also reports `format` (`flac`/`wav`), `output`, `out_bytes`, `restored_verified`, `restore_rt`.

---

## 5. Core Technical Rules

- **Core budget definition:** `budget_bytes = round(K * 1000 * duration_seconds / 8)`. `core_bytes` counts the 4-byte `fLaC` marker, 38-byte `STREAMINFO` block, and all final FLAC frames; metadata, cover art, and `SEEKTABLE` are counted separately. Without a rate ceiling, `budget_bytes` is `0`.
- **Final budget correction:** If reframed core size exceeds budget by `b > 0`, the encoder swaps cached packets minimizing `d / min(s, b)` (`s` = bytes saved, `d` = weighted distortion increase) and re-checks the final stream before writing; infeasible runs return exit `3`.
- **DualStream safety & rollback:** DualStream always verifies the main stream. Generated `.flatflacc` streams are self-decoded and checked sample-for-sample before commit, written as `.flatflacc` first and `.flac` second with rollback if the main commit fails. `--verify-pair` and `--restore` reject any CRC-32, SHA-256, MD5, length, or signed-rail range error without writing output. See [DUALSTREAM_FORMAT.md](DUALSTREAM_FORMAT.md).
- **Recompression guard:** Blocks prior FlatFLAC/lossyWAV inputs via `ENCODER` tags and variable leading-frame `wasted_bits` (constant zero-padded 16-in-24 / 20-in-24 masters pass cleanly). Override with `-f`.

---

## 6. Build & Regression Tests

```sh
# Native Linux x86_64 build (GCC/Clang + runtime libFLAC; no GPU SDK required)
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 cross-packaging (ziglang, PyQt6, PyInstaller; set FLATFLAC_DLL)
python src/native/build_all.py

# Regression suites (NumPy, SoundFile, flac; set FLAC_TEST_BIN if flac is not on PATH)
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python tests/test_dualstream.py
```
