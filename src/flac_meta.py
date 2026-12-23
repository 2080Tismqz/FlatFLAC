"""RFC 9639 FLAC metadata preservation, SEEKTABLE rebuilding, and anti-recompression detection."""
from __future__ import annotations

import struct
from pathlib import Path
from typing import Optional
import numpy as np

BLOCK_STREAMINFO = 0
BLOCK_PADDING = 1
BLOCK_APPLICATION = 2
BLOCK_SEEKTABLE = 3
BLOCK_VORBIS_COMMENT = 4
BLOCK_CUESHEET = 5
BLOCK_PICTURE = 6


def parse_flac_metadata_blocks(data: bytes | memoryview) -> tuple[list[tuple[int, bytes]], int]:
    """Parse all metadata blocks from a FLAC byte stream.

    Returns ([(block_type, payload_bytes), ...], audio_data_offset).
    """
    if len(data) < 42 or bytes(data[:4]) != b"fLaC":
        raise ValueError("Not a valid FLAC stream (missing fLaC magic)")
    pos = 4
    blocks: list[tuple[int, bytes]] = []
    while pos + 4 <= len(data):
        hdr = data[pos:pos + 4]
        is_last = (hdr[0] & 0x80) != 0
        btype = hdr[0] & 0x7F
        length = (hdr[1] << 16) | (hdr[2] << 8) | hdr[3]
        pos += 4
        if pos + length > len(data):
            raise ValueError("Truncated FLAC metadata block")
        blocks.append((btype, bytes(data[pos:pos + length])))
        pos += length
        if is_last:
            break
    if not blocks or blocks[0][0] != BLOCK_STREAMINFO or len(blocks[0][1]) != 34:
        raise ValueError("Invalid FLAC STREAMINFO block")
    return blocks, pos


def read_flac_metadata_file(path: Path) -> list[tuple[int, bytes]]:
    """Read only the metadata prefix of a FLAC file without loading audio frames."""
    blocks: list[tuple[int, bytes]] = []
    with path.open("rb") as f:
        if f.read(4) != b"fLaC":
            return []
        while True:
            hdr = f.read(4)
            if len(hdr) < 4:
                break
            is_last = (hdr[0] & 0x80) != 0
            btype = hdr[0] & 0x7F
            length = (hdr[1] << 16) | (hdr[2] << 8) | hdr[3]
            payload = f.read(length)
            if len(payload) < length:
                break
            blocks.append((btype, payload))
            if is_last:
                break
    return blocks


def decode_vorbis_comment(payload: bytes) -> tuple[str, list[str]]:
    """Decode a FLAC VORBIS_COMMENT block into (vendor_string, [KEY=VALUE, ...])."""
    if len(payload) < 8:
        return "", []
    vlen = struct.unpack_from("<I", payload, 0)[0]
    pos = 4 + vlen
    if pos + 4 > len(payload):
        return "", []
    vendor = payload[4:pos].decode("utf-8", errors="replace")
    count = struct.unpack_from("<I", payload, pos)[0]
    pos += 4
    comments: list[str] = []
    for _ in range(count):
        if pos + 4 > len(payload):
            break
        clen = struct.unpack_from("<I", payload, pos)[0]
        pos += 4
        if pos + clen > len(payload):
            break
        comments.append(payload[pos:pos + clen].decode("utf-8", errors="replace"))
        pos += clen
    return vendor, comments


def encode_vorbis_comment(vendor: str, comments: list[str]) -> bytes:
    """Encode (vendor_string, [KEY=VALUE, ...]) into a FLAC VORBIS_COMMENT payload."""
    vb = vendor.encode("utf-8")
    parts = [struct.pack("<I", len(vb)), vb, struct.pack("<I", len(comments))]
    for c in comments:
        cb = c.encode("utf-8")
        parts.append(struct.pack("<I", len(cb)))
        parts.append(cb)
    return b"".join(parts)


def build_seektable(frame_lengths: list[int], block_size: int, total_samples: int, fs: int, interval_s: float = 1.0) -> bytes:
    """Build a valid RFC 9639 SEEKTABLE matching the exact encoded audio frame byte offsets."""
    if not frame_lengths or block_size <= 0:
        return b""
    step = max(1, round(fs * interval_s / block_size))
    points = []
    offset = 0
    sample = 0
    for idx, flen in enumerate(frame_lengths):
        nsamp = min(block_size, total_samples - sample)
        if nsamp <= 0:
            break
        if idx % step == 0:
            points.append(struct.pack(">QQH", sample, offset, nsamp))
        offset += flen
        sample += nsamp
    return b"".join(points)


def inject_metadata(
    encoded_flac: bytes,
    source_blocks: list[tuple[int, bytes]],
    *,
    copy_metadata: bool = True,
    encoder_tag: Optional[str] = None,
    seektable_payload: Optional[bytes] = None,
) -> bytes:
    """Splice preserved metadata blocks + ENCODER tag + rebuilt SEEKTABLE into a freshly encoded FLAC stream.

    Always keeps the newly generated STREAMINFO (exact frame bounds, sample count, and decoded PCM MD5).
    """
    enc_blocks, audio_offset = parse_flac_metadata_blocks(encoded_flac)
    new_streaminfo = enc_blocks[0][1]

    # Extract existing vendor from freshly encoded VORBIS_COMMENT (if any)
    default_vendor = "FlatFLAC"
    for btype, payload in enc_blocks[1:]:
        if btype == BLOCK_VORBIS_COMMENT:
            default_vendor, _ = decode_vorbis_comment(payload)
            break

    preserved: list[tuple[int, bytes]] = []
    vorbis_vendor = default_vendor
    vorbis_comments: list[str] = []
    has_source_vorbis = False

    if copy_metadata and source_blocks:
        for btype, payload in source_blocks[1:]:
            if btype == BLOCK_VORBIS_COMMENT and not has_source_vorbis:
                vorbis_vendor, vorbis_comments = decode_vorbis_comment(payload)
                has_source_vorbis = True
            elif btype in (BLOCK_PICTURE, BLOCK_CUESHEET, BLOCK_APPLICATION):
                preserved.append((btype, payload))
            # Skip old PADDING and old SEEKTABLE (old SEEKTABLE byte offsets are invalid for re-encoded audio!)

    # Update ENCODER tag cleanly while preserving prior ENCODER as ENCODER_ORIG
    if encoder_tag:
        updated_comments: list[str] = []
        prior_encoders: list[str] = []
        has_orig = any(c.split("=", 1)[0].upper() == "ENCODER_ORIG" for c in vorbis_comments if "=" in c)
        for c in vorbis_comments:
            if "=" in c and c.split("=", 1)[0].upper() == "ENCODER":
                val = c.split("=", 1)[1].strip()
                if val:
                    prior_encoders.append(val)
            else:
                updated_comments.append(c)
        if prior_encoders and not has_orig:
            updated_comments.append(f"ENCODER_ORIG={prior_encoders[0]}")
        updated_comments.append(f"ENCODER={encoder_tag}")
        vorbis_comments = updated_comments

    out_blocks: list[tuple[int, bytes]] = [(BLOCK_STREAMINFO, new_streaminfo)]
    if seektable_payload:
        out_blocks.append((BLOCK_SEEKTABLE, seektable_payload))
    if has_source_vorbis or encoder_tag:
        out_blocks.append((BLOCK_VORBIS_COMMENT, encode_vorbis_comment(vorbis_vendor or default_vendor, vorbis_comments)))
    out_blocks.extend(preserved)

    chunks = [b"fLaC"]
    last_idx = len(out_blocks) - 1
    for idx, (btype, payload) in enumerate(out_blocks):
        if len(payload) >= (1 << 24):
            continue  # Skip oversized malformed metadata block (>16 MB)
        b0 = btype | (0x80 if idx == last_idx else 0x00)
        hdr = bytes([b0, (len(payload) >> 16) & 0xFF, (len(payload) >> 8) & 0xFF, len(payload) & 0xFF])
        chunks.append(hdr)
        chunks.append(payload)
    chunks.append(encoded_flac[audio_offset:])
    return b"".join(chunks)


def detect_recompression(
    source_blocks: list[tuple[int, bytes]],
    x: np.ndarray,
    bits: int,
) -> Optional[str]:
    """Detect prior lossy FLAC preprocessing (FlatFLAC / lossyWAV) via tags or trailing-zero frame pattern.

    Returns a descriptive warning string if recompression is detected, else None.
    """
    # 1. Tag inspection (definitive)
    for btype, payload in source_blocks:
        if btype == BLOCK_VORBIS_COMMENT:
            vendor, comments = decode_vorbis_comment(payload)
            for c in comments:
                if "=" in c:
                    k, v = c.split("=", 1)
                    if k.strip().upper() in ("ENCODER", "COMMENT", "DESCRIPTION"):
                        vl = v.lower()
                        if "flatflac" in vl:
                            return f"Input already tagged as FlatFLAC ({k}={v.strip()})"
                        if "lossywav" in vl:
                            return f"Input already tagged as lossyWAV ({k}={v.strip()})"
            if "flatflac" in vendor.lower() or "lossywav" in vendor.lower():
                return f"Input vendor indicates prior lossy preprocessing ({vendor})"

    # 2. First 32 active 2048-sample frames: check wasted_bits > 0 (L/R or integer Mid-Side)
    n_frames = min(32, len(x) // 2048)
    if n_frames < 4:
        return None

    def ctz(val: int) -> int:
        if val == 0:
            return bits
        return (val & -val).bit_length() - 1

    active_frames = 0
    wasted_frames = 0
    frame_wbs: list[int] = []
    for i in range(n_frames):
        seg = x[i * 2048:(i + 1) * 2048]
        # Skip silent frames
        or_all = int(np.bitwise_or.reduce(np.abs(seg).ravel()))
        if or_all == 0:
            continue
        active_frames += 1
        tz_lr = ctz(or_all)
        tz = tz_lr
        if seg.shape[1] == 2:
            l = seg[:, 0].astype(np.int64)
            r = seg[:, 1].astype(np.int64)
            d = l - r
            m = (l + r) >> 1
            or_ms = int(np.bitwise_or.reduce(np.abs(m))) | int(np.bitwise_or.reduce(np.abs(d)))
            tz_ms = ctz(or_ms)
            tz = max(tz_lr, tz_ms)
        frame_wbs.append(tz)
        if tz > 0:
            wasted_frames += 1

    if active_frames >= 4:
        ratio = wasted_frames / active_frames
        min_wb = min(frame_wbs)
        max_wb = max(frame_wbs)
        # Constant non-zero wasted_bits across all active frames (e.g. 16-in-24 or 20-in-24 lossless masters)
        # must NOT be flagged as previously lossy-compressed; require inter-frame variation (min_wb != max_wb).
        if ratio >= 0.65 and min_wb != max_wb:
            nz_shifts = sorted({wb for wb in frame_wbs if wb > 0})
            return (
                f"Detected varying wasted_bits > 0 in {wasted_frames}/{active_frames} leading frames "
                f"(range={min_wb}..{max_wb}, shifts={nz_shifts}); input appears already lossy-preprocessed"
            )
    return None
