# FlatFLAC DualStream (`.flatflacc`) v1 Format Specification

**Status:** Stable (FlatFLAC 1.4.1+)  
**Default Mode:** OFF (`--dualstream` opt-in)  
**Sidecar Extension:** `.flatflacc` (paired with standard RFC 9639 `.flac`)

---

## 1. Design Contract

FlatFLAC DualStream produces a two-file reversible archive:

1. **Main file (`<name>.flac`)**: A standard RFC 9639 FLAC bitstream that is **100% byte-identical** to single-stream FlatFLAC output. Any standard FLAC player/decoder can play it directly without needing `.flatflacc`. **The main file is lossy** (unless lossless fallback triggered); keeping both files is required for bit-exact lossless restoration.
2. **Correction sidecar (`<name>.flatflacc`)**: Stores the exact signed integer residual $E[i] = X[i] - Y[i]$ between original PCM $X$ and decoded main FLAC PCM $Y$, protected by **CRC-32**, **SHA-256**, and **RFC 1321 MD5** digests.

Because pairing binds to decoded PCM digests rather than container byte hashes, **retagging or updating cover art on `<name>.flac` does not break verification or restoration**, while any 1-bit PCM alteration, swapped sidecar, truncation, trailing garbage, or out-of-range overflow is guaranteed to fail verification and refuse restoration.

---

## 2. Binary Container Layout

All multi-byte integers are **little-endian**. Total header size is **140 bytes**.

| Offset | Size | Type | Field | Description |
|---:|---:|---|---|---|
| `0` | 4 | `char[4]` | `magic` | ASCII `"FFDS"` (`0x46 0x46 0x44 0x53`) |
| `4` | 2 | `uint16` | `version` | Format version; MUST be `1` |
| `6` | 2 | `uint16` | `header_bytes` | Header length in bytes; MUST be `140` |
| `8` | 4 | `uint32` | `flags` | Bit `0`: `FFDS_FLAG_ZERO` (`1` = all residuals are zero / lossless pair). Bits `1..31` MUST be `0`. |
| `12` | 4 | `uint32` | `sample_rate` | Sample rate in Hz (`8000..384000`) |
| `16` | 1 | `uint8` | `bits` | Bits per sample (`16` or `24`) |
| `17` | 1 | `uint8` | `channels` | Channel count (`1` or `2`) |
| `18` | 2 | `uint16` | `block_frames` | Frames per residual block (default `256`, valid `16..4096`) |
| `20` | 8 | `uint64` | `total_frames` | Exact total PCM frames (`> 0`) |
| `28` | 8 | `uint64` | `payload_bytes` | Exact byte length of payload immediately following header (`file_size == 140 + payload_bytes`) |
| `36` | 32 | `uint8[32]` | `base_pcm_id` | `SHA-256("FFPC" \| u8(1) \| u32le(sr) \| u8(bits) \| u8(ch) \| u64le(frames) \| packed_Y)` |
| `68` | 32 | `uint8[32]` | `orig_pcm_id` | `SHA-256("FFPC" \| u8(1) \| u32le(sr) \| u8(bits) \| u8(ch) \| u64le(frames) \| packed_X)` |
| `100` | 16 | `uint8[16]` | `base_pcm_md5` | RFC 1321 MD5 of interleaved little-endian `packed_Y` (matches main FLAC `STREAMINFO` MD5) |
| `116` | 16 | `uint8[16]` | `orig_pcm_md5` | RFC 1321 MD5 of interleaved little-endian `packed_X` (matches restored FLAC `STREAMINFO` MD5) |
| `132` | 4 | `uint32` | `payload_crc32` | IEEE CRC-32 of `payload[0 .. payload_bytes - 1]` |
| `136` | 4 | `uint32` | `header_crc32` | IEEE CRC-32 of `header[0 .. 135]` |

`packed_PCM` is interleaved signed little-endian integer samples: 2 bytes/sample for 16-bit, 3 bytes/sample for 24-bit.

---

## 3. Block-Wise Optimal Payload Coding

The stream is partitioned into consecutive blocks of `bn = min(block_frames, total_frames - pos)` frames.

- For **stereo (`channels == 2`)**, each block starts with a 1-byte stereo mode header `sbh`:
  - `0x00`: Stereo zero block (0 bytes; both channels = 0).
  - `0x01`: Independent L/R (channel L sub-block, then channel R sub-block).
  - `(tz << 2) | 0x02` (`tz in [0 .. bits-1]`): **Rotated $qD_2$ Mid/Side Parity Bijection** after common trailing-zero shift `>> tz`: $e_m = l_s + r_s$, $e_{s,h} = (l_s - r_s - (e_m \bmod 2)) / 2$ (followed by sub-block $e_m$, then sub-block $e_{s,h}$).
- For **mono (`channels == 1`)**, each block is a single channel sub-block.

Each channel sub-block starts with a 1-byte header (`mode = bh >> 6`, `param = bh & 0x3F`) selecting the smallest byte representation:

| `bh` | Mode | Coding | Constraints |
|---|---|---|---|
| `0x00` | `0` | **Zero Sub-Block** | `param == 0`. Zero payload bytes; all `bn` values equal `0`. |
| `0x40 \| tz` | `1` | **Wasted-Bits + Range-Tight Truncated Binary** | `tz in [0 .. bits-1]` trailing zeros stripped; followed by ZigZag LEB128 `min_v`, unsigned LEB128 `range - 1`, and LSB-first phased-in binary codes. Unused trailing bits in the final byte MUST be `0`. |
| `0x80 \| k` | `2` | **Golomb-Rice on ZigZag (`tz = 0`)** | `k in [0 .. bits+1]`. Unary `q` (`q` zeros + `1`) + `k`-bit LSB-first remainder. Unused trailing bits MUST be `0`. |
| `0xC0 \| k` | `3` | **Shifted Golomb-Rice (`tz > 0`)** | `k in [0 .. bits+1]`, followed by 1-byte `tz in [1 .. bits-1]`, then Golomb-Rice on `ZigZag(val >> tz)`. Unused trailing bits MUST be `0`. |

---

## 4. Strict Verification & Reconstruction Rules

During `--verify-pair` and `--restore`, decoders MUST enforce all checks before producing any output:

1. Validate `magic`, `header_crc32`, `version == 1`, `header_bytes == 140`, reserved flags `== 0`, valid stream geometry, exact file size (reject truncation and trailing bytes), and `payload_crc32`.
2. Decode main `.flac` to PCM $Y$ and verify geometry (`sr`, `bits`, `ch`, `frames`).
3. Verify **both** `base_pcm_id` (SHA-256) **and** `base_pcm_md5` (RFC 1321 MD5) against decoded $Y$. Any mismatch fails immediately (`FFDS_ERR_BASE_MISMATCH`).
4. Decode residuals strictly: reject unknown modes, out-of-range `w`/`k`, non-zero padding bits, premature EOF, trailing payload bytes, or any `int64` reconstruction $X'[i] = Y[i] + E[i]$ outside $[-2^{b-1},\, 2^{b-1}-1]$ (**zero saturation**).
5. Verify **both** `orig_pcm_id` (SHA-256) **and** `orig_pcm_md5` (RFC 1321 MD5) against reconstructed $X'$. Any mismatch fails immediately (`FFDS_ERR_ORIG_MISMATCH`).
6. On `--restore` to `.flac`: write standard lossless FLAC inheriting metadata (`VORBIS_COMMENT`, `PICTURE`, `CUESHEET`, `APPLICATION`) and freshly rebuilt `SEEKTABLE`, then independently decode the generated FLAC in-process to confirm libFLAC CRC/MD5, `STREAMINFO` MD5 `== orig_pcm_md5`, and sample-exact PCM before atomic file commit.

---

## 5. Fixed v1 Binary Test Vector

Input: 32-frame mono 16-bit 48 kHz ramp `x = [-16, -15, ..., 15]`, lossless zero-residual pair (`X == Y`):

- Total file size: `141` bytes (`140`-byte header + `1`-byte `0x00` zero-block payload)
- `magic = "FFDS"`, `version = 1`, `header_bytes = 140`, `flags = 1`
- `sample_rate = 48000`, `bits = 16`, `channels = 1`, `block_frames = 256`, `total_frames = 32`, `payload_bytes = 1`
- `base_pcm_md5 == orig_pcm_md5 == MD5(packed_x)`
- `base_pcm_id == orig_pcm_id == SHA256("FFPC\x01" + u32le(48000) + "\x10\x01" + u64le(32) + packed_x)`
- `payload_crc32 = CRC32(b"\x00") = 0xd202ef8d`
- `header_crc32 = CRC32(header[0..135])`
