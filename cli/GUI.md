# FlatFLAC 1.4.1 Desktop GUI Reference

**English** | [简体中文](GUI.zh-CN.md)

`FlatFLAC-GUI` is the cross-platform desktop frontend for the native C11 `flatflac` binary. It provides three tabs: **Encode**, **DualStream**, and **Analyze**. Encoding is lossy by default; keep original files or enable DualStream and keep both `.flac` and `.flatflacc` for lossless restoration.

![FlatFLAC 1.4.1 GUI](../docs/gui.png)

---

## 1. Installation & Launch

| Platform | Package | How to Run |
|---|---|---|
| Windows x64 | `flatflac-1.4.1-win64-standalone.zip` | Extract anywhere and run `FlatFLAC-GUI.exe` (bundles Python, PyQt6, `flatflac.exe`, and `libFLAC.dll`) |
| Debian / Ubuntu amd64 | `flatflac-desktop_1.4.1-1_amd64.deb` | `sudo apt install ./flatflac-desktop_1.4.1-1_amd64.deb`, then launch **FlatFLAC** from the menu or run `flatflac-gui` |
| Generic Linux x86_64 | `flatflac-1.4.1-linux-amd64.tar.gz` | Extract and run `./flatflac-gui` (requires system `python3-pyqt6` and `libflac`) |

---

## 2. Controls & Tabs Reference

### 2.1 Encode Tab

| Control | CLI Equivalent | Function |
|---|---|---|
| Drop zone / `+ Add Files` / `+ Add Folder` | input path(s) | Add FLAC, WAV, or AIFF files and folders (`.flatflacc` sidecars are ignored automatically) |
| Row checkboxes / `Remove checked` / `Clear` | — | Remove rows from the queue only without touching source files; all remaining rows are encoded |
| Output path / `Change` / `Reset` | `-o <dir>` | Defaults to `flatflac_output` beside inputs or inside an imported folder preserving relative paths; `Reset` restores default and clears `In-place` |
| `In-place` | `--in-place` | Atomically replace source files; automatically disabled when DualStream is checked |
| `Compact 50dB` / `Balanced 55dB` / `Quality 60dB` | `--auto compact\|balanced\|quality` | Whole-track SNR presets (default: 55 dB) |
| `Custom SNR` | `--snr <dB>` | Custom whole-track SNR floor (`30.79..96.0 dB`) |
| `Bitrate` | `--bitrate <kbps>` | Core audio bitrate ceiling (mutually exclusive with SNR modes) |
| `Compat (2048)` | `--compat` | Fixed 2048-sample frames (`blocking_strategy=0`) for older players rejecting variable blocks |
| `Verify` | `--verify` | In-process `libFLAC` CRC/MD5 decode + AVX2 distortion, clipping, and bound audit before write (on by default) |
| `Device` (`Auto` / `CPU` / `GPU`) | `--backend` / `--device` | `Auto` uses CPU below 15 s and auto-selects GPU on longer tracks; `GPU` lets you switch `Vulkan` / `OpenCL` and pick a device by name |
| `DualStream (also write .flatflacc)` | `--dualstream` | Emit sibling `.flatflacc` sidecar while keeping main `.flac` byte-identical; disables `In-place` and enables pair-aware numbering |
| `Start Encoding` / `Stop` / `Open Output` | — | Start parallel encoding, terminate active workers, or open the output folder |

### 2.2 Advanced Drawer (click `Advanced` in the top bar)

| Control | CLI Equivalent | Function |
|---|---|---|
| `Max Bitrate (kbps)` | `--max-bitrate <kbps>` | Core bitrate ceiling paired with SNR modes (ceiling takes priority) |
| `Parallel tracks` / `Total threads` | `-j` / `-w` | Simultaneous files and shared CPU worker budget across the queue (displays exact per-slot split) |
| `Import subfolders` | `-r` | Controls whether folder imports recurse into subdirectories |
| `Keep smaller original` | `--keep-smaller` | Keeps source FLAC byte-exact if encode is not smaller (writes zero-residual `.flatflacc` in DualStream mode) |
| `Skip existing` / `Force / allow re-encode` | `--skip-existing` / `--force` | Mutually exclusive: skip existing outputs, or overwrite outputs and bypass the recompression guard |
| `Dry run` / `Strip metadata` / `No ENCODER tag` | `--dry-run` / `--no-metadata` / `--no-encoder-tag` | Validate without writing, omit tags/cover art, or omit `ENCODER` tag |
| Command preview + `Copy CLI` | — | Shows the first task's command; `Copy CLI` copies the full executable path and flags |

### 2.3 DualStream Tab

DualStream encoding requires verification and disables forced overwrite. A conflict on either path assigns a shared new number to both files. Changing the main file clears the old result and looks up its matching correction file.

| Control | CLI Equivalent | Function |
|---|---|---|
| Card drop / `Main File (.flac)` / `Correction (.flatflacc)` | `--verify-pair` / `--restore` / `--correction` | Drop either `.flac` or `.flatflacc` anywhere on the card; sibling path and restore destination auto-fill and update when switching tracks |
| `Restore Output` + `FLAC (keep tags/art)` / `WAV (uncompressed)` | `-o <out.flac\|out.wav>` | One-click format switch updating the output extension automatically |
| `Overwrite existing target` | `--force` | Allow overwriting an existing restore destination file |
| `Verify Pair` | `--verify-pair --json` | Checks Header/Payload CRC-32, SHA-256, and RFC 1321 MD5; displays pair size, max error, and digest status |
| `Restore Lossless` / `Open Restored Folder` | `--restore --json` | Restores bit-exact lossless audio after all hash checks pass; clears stale KPI cards on failure |

### 2.4 Analyze Tab

| Control | CLI Equivalent | Function |
|---|---|---|
| Card drop / `Encoded File` / `Reference Lossless` | `<enc> --analyze <ref> --json` | Drop two files together to populate both fields, or browse individually |
| `Run AVX2 Audit` | `--analyze` | Shows 6 KPI cards: Whole-Track SNR, P01/P10, SegSNR, Size & Bitrate, Clip/$T_{ijh}$/MD5 compliance, and AVX2 audit time |

---

## 3. Common Workflows & Shortcuts

### Workflow 1: Batch-Encode a Music Folder
1. Drop a folder onto the **Encode** tab; files expand with their original sizes.
2. Pick a quality preset (for example **Balanced 55dB**); enable **Compat (2048)** for legacy hardware players.
3. Keep default `flatflac_output` or click **Change** to pick a destination folder.
4. Click **Start Encoding**. If name conflicts exist, a single preview dialog lists all numbered destinations (`song (1).flac`, etc.) before any file is written.
5. Inspect per-track and total size diffs in **Before -> After** (hover for exact bytes, hover bitrate for core budget headroom), then click **Open Output**.

### Workflow 2: Create a DualStream Pair and Restore Losslessly
1. Check **DualStream (also write `.flatflacc`)** on the **Encode** tab and run encoding.
2. Completed rows show both main and `.flatflacc` sizes with status `Done [DS✓]`.
3. Right-click a completed row and choose **Open in DualStream Verify / Restore** (or drop `.flac` / `.flatflacc` directly onto the **DualStream** tab).
4. Click **Verify Pair** to confirm CRC-32 + SHA-256 + MD5, pick **FLAC (keep tags/art)** or **WAV (uncompressed)**, and click **Restore Lossless**.

### Workflow 3: Audit Any Encoded Track
1. Open the **Analyze** tab and drop both the encoded file and the lossless master onto the card.
2. Click **Run AVX2 Audit** to inspect whole-track SNR, weak-section P01/P10, clip count, and $T_{ijh}$ compliance.

### Shortcuts & Safeguards
- **Double-click a queue row:** Opens the source folder and highlights the original file.
- **Language switch:** Click `EN` / `中文` in the top-right bar to switch UI and rendered results live.
- **Close guard:** Prevents closing the window while encoding, restoring, or auditing is active.
