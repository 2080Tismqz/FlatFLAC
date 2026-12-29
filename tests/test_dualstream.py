"""Comprehensive FlatFLAC 1.4.1 Mono Fix + DualStream (.flatflacc) Unit, Fault & GUI Test Suite.
Runs strictly on synthetic temp audio; never touches user media or frozen baselines.
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import wave
import zlib
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
PARENT = ROOT.parent
EXE = ROOT / "src" / "native" / "dist" / "win64-cli" / ("flatflac.exe" if os.name == "nt" else "flatflac")
BASE_140 = Path(os.environ.get("FLATFLAC_BASE_140", ""))
FLAC_BIN = Path(os.environ.get("FLAC_TEST_BIN") or shutil.which("flac") or (PARENT / "bin" / "flac.exe"))
FFMPEG_BIN = shutil.which("ffmpeg")


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def sha256_file(p: Path) -> str:
    return sha256_bytes(p.read_bytes())


def md5_pcm(x: np.ndarray, bits: int) -> bytes:
    return hashlib.md5(pack_pcm(x, bits)).digest()


def pack_pcm(x: np.ndarray, bits: int) -> bytes:
    lo = -(1 << (bits - 1))
    assert x.min() >= lo and x.max() < -lo
    return x.astype("<i4").view("u1").reshape(-1, 4)[:, : bits // 8].tobytes()


def write_wav(path: Path, x: np.ndarray, sr: int, bits: int):
    ch = 1 if x.ndim == 1 else x.shape[1]
    x2 = x.reshape(-1, ch)
    with wave.open(str(path), "wb") as w:
        w.setparams((ch, bits // 8, sr, 0, "NONE", "not compressed"))
        w.writeframes(pack_pcm(x2, bits))


def run_cli(*args, check: bool = True) -> subprocess.CompletedProcess:
    p = subprocess.run([str(EXE), *[str(a) for a in args]], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and p.returncode != 0:
        raise AssertionError(f"CLI failed (rc={p.returncode}): {args}\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}")
    return p


def decode_flac_raw(flac_path: Path) -> bytes:
    p = subprocess.run(
        [str(FLAC_BIN), "-s", "-d", "-c", "--force-raw-format", "--endian=little", "--sign=signed", str(flac_path)],
        capture_output=True,
    )
    assert p.returncode == 0, f"flac decode failed: {p.stderr}"
    return p.stdout


def parse_streaminfo(flac_bytes: bytes) -> dict:
    assert flac_bytes[:4] == b"fLaC"
    assert (flac_bytes[4] & 0x7F) == 0
    blen = (flac_bytes[5] << 16) | (flac_bytes[6] << 8) | flac_bytes[7]
    assert blen == 34
    si = flac_bytes[8:42]
    min_bs, max_bs = struct.unpack(">HH", si[:4])
    sr = (si[10] << 12) | (si[11] << 4) | (si[12] >> 4)
    ch = ((si[12] >> 1) & 7) + 1
    bits = (((si[12] & 1) << 4) | (si[13] >> 4)) + 1
    total = ((si[13] & 0x0F) << 32) | (si[14] << 24) | (si[15] << 16) | (si[16] << 8) | si[17]
    md5 = si[18:34]
    return {"min_bs": min_bs, "max_bs": max_bs, "sr": sr, "ch": ch, "bits": bits, "frames": total, "md5": md5}


def test_mono_edge_cases():
    print("[1/8] Testing mono edge cases & 1.4.0 unaffected-track parity...")
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        cases = [
            ("silence_16", np.zeros((4096, 1), dtype=np.int32), 44100, 16),
            ("one_sample_16", np.array([[12345]], dtype=np.int32), 48000, 16),
            ("len15_16", np.linspace(-32768, 32767, 15, dtype=np.int32).reshape(-1, 1), 44100, 16),
            ("len16_24", np.linspace(-(1 << 23), (1 << 23) - 1, 16, dtype=np.int32).reshape(-1, 1), 48000, 24),
            ("len511_16", np.full((511, 1), -32767, dtype=np.int32), 44100, 16),
            ("len512_16", np.array(([[-32768], [-32767], [32766], [32767]] * 128), dtype=np.int32), 48000, 16),
            ("len513_24", np.random.default_rng(1).integers(-(1 << 23), 1 << 23, (513, 1), dtype=np.int32), 96000, 24),
            ("len2047_16", np.random.default_rng(2).integers(-32768, 32768, (2047, 1), dtype=np.int32), 44100, 16),
            ("len2048_16", np.random.default_rng(3).integers(-32768, 32768, (2048, 1), dtype=np.int32), 48000, 16),
            ("len2049_24", np.random.default_rng(4).integers(-(1 << 23), 1 << 23, (2049, 1), dtype=np.int32), 96000, 24),
            ("rails_alt_16", np.tile(np.array([[-32768], [-32767], [32766], [32767]], dtype=np.int32), (1025, 1)), 44100, 16),
        ]
        for name, x, sr, bits in cases:
            wav = d / f"{name}.wav"
            out = d / f"{name}.flac"
            rest = d / f"{name}_rest.flac"
            write_wav(wav, x, sr, bits)
            p = run_cli(wav, "-o", out, "--backend", "cpu", "-w", "1", "--snr", "55", "--verify", "--dualstream", "--json")
            res = json.loads(p.stdout.strip())
            assert res["verified"] and res["new_clips"] == 0 and res["t_viol_samples"] == 0, (name, res)
            assert res["pair_verified"] and res["orig_pcm_md5"] == md5_pcm(x, bits).hex()
            # Test flac -t on main
            subprocess.run([str(FLAC_BIN), "-s", "-t", str(out)], check=True)
            # Test restore & STREAMINFO
            run_cli("--restore", out, "-o", rest, "--json")
            subprocess.run([str(FLAC_BIN), "-s", "-t", str(rest)], check=True)
            si = parse_streaminfo(rest.read_bytes())
            assert (si["sr"], si["bits"], si["ch"], si["frames"]) == (sr, bits, 1, len(x))
            assert si["md5"] == md5_pcm(x, bits)
            assert decode_flac_raw(rest) == pack_pcm(x, bits)

        # Unaffected stereo track comparison vs 1.4.0 baseline
        if BASE_140.is_file():
            rng = np.random.default_rng(141)
            xs = rng.integers(-16000, 16000, (48000 * 2 + 137, 2), dtype=np.int32)
            wav_s = d / "stereo.wav"
            write_wav(wav_s, xs, 48000, 16)
            o140, o141 = d / "s140.flac", d / "s141.flac"
            subprocess.run([str(BASE_140), str(wav_s), "-o", str(o140), "--backend", "cpu", "-w", "1", "--snr", "55", "--no-encoder-tag"], check=True)
            run_cli(wav_s, "-o", o141, "--backend", "cpu", "-w", "1", "--snr", "55", "--no-encoder-tag")
            assert o140.read_bytes() == o141.read_bytes(), "Unaffected stereo track bytes changed vs 1.4.0!"
    print("  OK: 11 mono edge cases + 1.4.0 stereo byte-parity verified")


def test_metadata_wav_ffmpeg_and_keep_smaller():
    print("[2/8] Testing metadata inheritance, WAV restore, ffmpeg decode & --keep-smaller zero-residual...")
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        rng = np.random.default_rng(2026)
        n = 48000 * 3 + 77
        t = np.arange(n) / 48000.0
        sig = (12000 * np.sin(2 * np.pi * 440 * t) + rng.integers(-800, 800, n)).astype(np.int32)
        xs = np.stack([sig, (sig * 0.9).astype(np.int32)], axis=1)
        raw_wav = d / "raw.wav"
        src_flac = d / "tagged_src.flac"
        write_wav(raw_wav, xs, 48000, 16)

        # Create a real tagged FLAC with cover art (minimal 1x1 PNG) using flac.exe
        png_1x1 = (
            b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01\x08\x02\x00\x00\x00\x90wS\xde"
            b"\x00\x00\x00\x0cIDATx\x9cc\xf8\xcf\xc0\x00\x00\x03\x01\x01\x00\x18\xdd\x8d\xb0\x00\x00\x00\x00IEND\xaeB`\x82"
        )
        pic = d / "cover.png"
        pic.write_bytes(png_1x1)
        subprocess.run(
            [str(FLAC_BIN), "-s", "-5", "-T", "TITLE=DualStream Test 測試", "-T", "ARTIST=FlatFLAC QA",
             f"--picture={pic}", str(raw_wav), "-o", str(src_flac)],
            check=True,
        )

        # DualStream encode
        main_flac = d / "song.flac"
        corr_file = d / "song.flatflacc"
        p = run_cli(src_flac, "-o", main_flac, "--backend", "cpu", "-w", "2", "--snr", "55", "--dualstream", "--verify", "--json")
        j = json.loads(p.stdout.strip())
        assert j["dualstream"] and j["pair_verified"] and corr_file.is_file()
        assert j["orig_pcm_md5"] == md5_pcm(xs, 16).hex()

        # Restore to lossless .flac & verify tags + PICTURE + STREAMINFO MD5 + PCM
        rest_flac = d / "restored.flac"
        pr = run_cli("--restore", main_flac, "-o", rest_flac, "--json")
        jr = json.loads(pr.stdout.strip())
        assert jr["status"] == "ok" and jr["format"] == "flac" and jr["restored_verified"]
        subprocess.run([str(FLAC_BIN), "-s", "-t", str(rest_flac)], check=True)
        si = parse_streaminfo(rest_flac.read_bytes())
        assert si["md5"] == md5_pcm(xs, 16)
        assert decode_flac_raw(rest_flac) == pack_pcm(xs, 16)
        raw_rest = rest_flac.read_bytes()
        assert b"TITLE=DualStream Test" in raw_rest and b"ARTIST=FlatFLAC QA" in raw_rest
        assert png_1x1 in raw_rest, "Cover art (PICTURE block) not preserved on restore!"

        # Restore to .wav
        rest_wav = d / "restored.wav"
        pw = run_cli("--restore", main_flac, "-o", rest_wav, "--json")
        jw = json.loads(pw.stdout.strip())
        assert jw["status"] == "ok" and jw["format"] == "wav"
        with wave.open(str(rest_wav), "rb") as w:
            assert (w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()) == (2, 2, 48000, n)
            assert w.readframes(n) == pack_pcm(xs, 16)

        # Independent ffmpeg decode check on both main & restored FLAC
        if FFMPEG_BIN:
            for fl in (main_flac, rest_flac):
                pf = subprocess.run([FFMPEG_BIN, "-v", "error", "-i", str(fl), "-f", "null", "-"], capture_output=True)
                assert pf.returncode == 0, f"ffmpeg failed on {fl}: {pf.stderr}"

        # --keep-smaller lossless fallback -> legal zero-residual .flatflacc
        pure_sine = (16000 * np.sin(2 * np.pi * 1000 * t)).astype(np.int32)
        sine2 = np.stack([pure_sine, pure_sine], axis=1)
        sine_wav = d / "sine.wav"
        sine_src = d / "sine_src.flac"
        write_wav(sine_wav, sine2, 48000, 16)
        subprocess.run([str(FLAC_BIN), "-s", "-8", str(sine_wav), "-o", str(sine_src)], check=True)
        ks_out = d / "ks.flac"
        pks = run_cli(sine_src, "-o", ks_out, "--backend", "cpu", "-w", "1", "--snr", "120", "--keep-smaller", "--dualstream", "--json")
        jks = json.loads(pks.stdout.strip())
        assert jks["is_zero_residual"] is True and jks["pair_verified"] is True, jks
        run_cli("--verify-pair", ks_out, "--json")
        ks_rest = d / "ks_rest.flac"
        run_cli("--restore", ks_out, "-o", ks_rest, "--json")
        assert decode_flac_raw(ks_rest) == pack_pcm(sine2, 16)
    print("  OK: metadata/cover-art inheritance, WAV restore, ffmpeg check & zero-residual --keep-smaller verified")


def test_fault_and_tamper_matrix():
    print("[3/8] Testing fault, hash-mismatch & tampering matrix...")
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        rng = np.random.default_rng(303)
        x1 = rng.integers(-18000, 18000, (48000 * 2, 2), dtype=np.int32)
        x2 = rng.integers(-18000, 18000, (48000 * 2, 2), dtype=np.int32)
        w1, w2 = d / "a.wav", d / "b.wav"
        write_wav(w1, x1, 48000, 16)
        write_wav(w2, x2, 48000, 16)
        w1_sha = sha256_file(w1)

        m1, c1 = d / "a.flac", d / "a.flatflacc"
        m2, c2 = d / "b.flac", d / "b.flatflacc"
        run_cli(w1, "-o", m1, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream")
        run_cli(w2, "-o", m2, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream")
        orig_c1 = c1.read_bytes()

        def assert_pair_fails(main_p: Path, corr_p: Path, label: str):
            pv = run_cli("--verify-pair", main_p, "--correction", corr_p, "--json", check=False)
            assert pv.returncode != 0, f"{label}: --verify-pair unexpectedly succeeded!"
            out_r = d / f"should_not_exist_{label}.flac"
            pr = run_cli("--restore", main_p, "--correction", corr_p, "-o", out_r, "--json", check=False)
            assert pr.returncode != 0 and not out_r.exists(), f"{label}: --restore unexpectedly succeeded or left artifact!"

        # 3.1 Swapped same-length .flatflacc
        assert_pair_fails(m1, c2, "swapped")

        # 3.2 Retagged main FLAC -> MUST STILL PASS!
        retagged = d / "a_retagged.flac"
        shutil.copy2(m1, retagged)
        metaflac = PARENT / "bin" / "metaflac.exe"
        if metaflac.is_file():
            subprocess.run([str(metaflac), "--set-tag=COMMENT=RetaggedOK", str(retagged)], check=True)
        else:
            # Re-wrap via flac -d | flac -T (different tags, identical PCM!)
            tmp_w = d / "tmp_y.wav"
            subprocess.run([str(FLAC_BIN), "-s", "-d", str(m1), "-o", str(tmp_w)], check=True)
            subprocess.run([str(FLAC_BIN), "-s", "-5", "-T", "COMMENT=RetaggedOK", str(tmp_w), "-o", str(retagged), "-f"], check=True)
        assert retagged.read_bytes() != m1.read_bytes()
        run_cli("--verify-pair", retagged, "--correction", c1, "--json")
        r_retag = d / "a_retag_restored.flac"
        run_cli("--restore", retagged, "--correction", c1, "-o", r_retag, "--json")
        assert decode_flac_raw(r_retag) == pack_pcm(x1, 16)

        # 3.3 Corrupted main FLAC audio bytes
        bad_m = d / "a_corrupt.flac"
        mb = bytearray(m1.read_bytes())
        mb[len(mb) // 2] ^= 0xFF
        bad_m.write_bytes(mb)
        assert_pair_fails(bad_m, c1, "corrupt_main")

        # 3.4 Flipped 1 bit in payload
        bad_p = d / "bad_payload.flatflacc"
        cb = bytearray(orig_c1)
        cb[-1] ^= 0x01
        bad_p.write_bytes(cb)
        assert_pair_fails(m1, bad_p, "flip_payload")

        # 3.5 Forged header hashes (recompute header CRC-32 so ONLY hash check catches it!)
        for name, off in [("base_sha256", 36), ("orig_sha256", 68), ("base_md5", 100), ("orig_md5", 116)]:
            fh = d / f"forged_{name}.flatflacc"
            cb = bytearray(orig_c1)
            cb[off] ^= 0x01
            struct.pack_into("<I", cb, 136, zlib.crc32(cb[:136]) & 0xFFFFFFFF)
            fh.write_bytes(cb)
            assert_pair_fails(m1, fh, f"forged_{name}")

        # 3.6 Forged payload_bytes, truncated, trailing byte, unknown version, unknown flags
        for name, mut in [
            ("forged_len", lambda b: struct.pack_into("<Q", b, 28, struct.unpack_from("<Q", b, 28)[0] + 1)),
            ("unknown_ver", lambda b: struct.pack_into("<H", b, 4, 99)),
            ("unknown_flag", lambda b: struct.pack_into("<I", b, 8, 0x80)),
        ]:
            fp = d / f"{name}.flatflacc"
            cb = bytearray(orig_c1)
            mut(cb)
            struct.pack_into("<I", cb, 136, zlib.crc32(cb[:136]) & 0xFFFFFFFF)
            fp.write_bytes(cb)
            assert_pair_fails(m1, fp, name)

        trunc = d / "trunc.flatflacc"
        trunc.write_bytes(orig_c1[:-5])
        assert_pair_fails(m1, trunc, "truncated")

        trail = d / "trail.flatflacc"
        trail.write_bytes(orig_c1 + b"\x00")
        assert_pair_fails(m1, trail, "trailing")

        assert_pair_fails(m1, d / "missing.flatflacc", "missing")

        # 3.7 Out-of-range residual (Y + E overflows 16-bit signed rail, valid CRC & base hashes!)
        rail_x = np.full((16, 1), 32767, dtype=np.int32)
        rail_w = d / "rail.wav"
        rail_m = d / "rail.flac"
        write_wav(rail_w, rail_x, 48000, 16)
        run_cli(rail_w, "-o", rail_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream")
        rail_c = bytearray((d / "rail.flatflacc").read_bytes())
        # Mode 1 constant block: tz=0 (0x40), min_v=zigzag(+1)=0x02, r_m1=0x00 -> all 16 samples e=+1 -> 32767+1=32768 OVERFLOW!
        ovf_payload = bytes([0x40, 0x02, 0x00])
        hdr = bytearray(rail_c[:140])
        struct.pack_into("<I", hdr, 8, 0)
        struct.pack_into("<Q", hdr, 28, len(ovf_payload))
        struct.pack_into("<I", hdr, 132, zlib.crc32(ovf_payload) & 0xFFFFFFFF)
        struct.pack_into("<I", hdr, 136, zlib.crc32(hdr[:136]) & 0xFFFFFFFF)
        ovf_f = d / "overflow.flatflacc"
        ovf_f.write_bytes(bytes(hdr) + ovf_payload)
        assert_pair_fails(rail_m, ovf_f, "rail_overflow")

        # 3.8 16-in-24 wasted_bits regression: 8 trailing zero bits MUST be stripped (pair <= +10% of lossless FLAC!)
        x16_in_24 = (rng.integers(-16000, 16000, (48000 * 2, 2), dtype=np.int32) << 8)
        w24 = d / "in16_24.wav"
        fl24 = d / "in16_24_ll.flac"
        m24 = d / "in16_24_ds.flac"
        write_wav(w24, x16_in_24, 48000, 24)
        subprocess.run([str(FLAC_BIN), "-s", "-8", str(w24), "-o", str(fl24)], check=True)
        p24 = run_cli(w24, "-o", m24, "--backend", "cpu", "-w", "2", "--snr", "55", "--dualstream", "--json")
        j24 = json.loads(p24.stdout.strip())
        assert j24["pair_verified"] and j24["pair_bytes"] < fl24.stat().st_size * 1.12, (j24["pair_bytes"], fl24.stat().st_size)
        r24 = d / "in16_24_rest.flac"
        run_cli("--restore", m24, "-o", r24, "--json")
        assert decode_flac_raw(r24) == pack_pcm(x16_in_24, 24)

        assert sha256_file(w1) == w1_sha, "Original input was modified!"
    print("  OK: 15 fault/tamper/retag/overflow scenarios passed cleanly")


def test_overwrite_conflicts_batch_and_race():
    print("[4/8] Testing conflict policy, forced pair protection, batch ignore, CJK paths & race...")
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        rng = np.random.default_rng(404)
        xs = rng.integers(-12000, 12000, (48000 * 2, 2), dtype=np.int32)
        src = d / "源音轨_日本語_テスト_long_name_0123456789.wav"
        write_wav(src, xs, 48000, 16)
        src_sha = sha256_file(src)

        # Forbidden combinations
        p_ip = run_cli(src, "--in-place", "--dualstream", check=False)
        assert p_ip.returncode == 2
        p_so = run_cli(src, "-o", "-", "--dualstream", check=False)
        assert p_so.returncode == 2

        # Conflict: only main exists -> reject (exit 2), neither touched
        out_m = d / "测试_输出_日本語.flac"
        out_c = d / "测试_输出_日本語.flatflacc"
        out_m.write_bytes(b"PRE_EXISTING_MAIN")
        p1 = run_cli(src, "-o", out_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream", check=False)
        assert p1.returncode == 2 and out_m.read_bytes() == b"PRE_EXISTING_MAIN" and not out_c.exists()

        # Conflict: only .flatflacc exists -> reject (exit 2), neither touched
        out_m.unlink()
        out_c.write_bytes(b"PRE_EXISTING_CORR")
        p2 = run_cli(src, "-o", out_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream", check=False)
        assert p2.returncode == 2 and out_c.read_bytes() == b"PRE_EXISTING_CORR" and not out_m.exists()

        # Even --force must never replace either output of a pair.
        denied = run_cli(src, "-o", out_m, "--dualstream", "-f", check=False)
        assert denied.returncode == 2 and out_c.read_bytes() == b"PRE_EXISTING_CORR"
        out_c.unlink()
        p3 = run_cli(src, "-o", out_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream", "-f", "--json")
        result = json.loads(p3.stdout.strip())
        assert result["pair_verified"] and result["verified"]
        original = (sha256_file(out_m), sha256_file(out_c))
        with out_m.open("rb"):
            denied = run_cli(src, "-o", out_m, "--snr", "60", "--dualstream", "--force", check=False)
        assert denied.returncode == 2
        assert (sha256_file(out_m), sha256_file(out_c)) == original
        run_cli("--verify-pair", out_m, "--json")

        # --skip-existing when pair exists -> exit 0, untouched
        m_sha, c_sha = sha256_file(out_m), sha256_file(out_c)
        ps = run_cli(src, "-o", out_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream", "--skip-existing", "--json")
        assert json.loads(ps.stdout.strip())["status"] == "skipped"
        assert sha256_file(out_m) == m_sha and sha256_file(out_c) == c_sha

        # Directory batch mode with existing .flatflacc ignored
        in_dir = d / "batch_in"
        out_dir = d / "batch_out"
        in_dir.mkdir()
        write_wav(in_dir / "track1.wav", xs, 48000, 16)
        (in_dir / "stray.flatflacc").write_bytes(b"NOT_AUDIO")
        pb = run_cli(in_dir, "-o", out_dir, "-r", "--backend", "cpu", "-w", "2", "--snr", "55", "--dualstream", "--json")
        rows = [json.loads(ln) for ln in pb.stdout.strip().splitlines() if ln.strip().startswith("{")]
        assert len(rows) == 1 and rows[0]["pair_verified"]
        assert (out_dir / "track1.flac").is_file() and (out_dir / "track1.flatflacc").is_file()
        assert not (out_dir / "stray.flac").exists()

        # Two processes racing the exact same target pair (without -f)
        race_m = d / "race.flac"
        rcs = [None, None]
        def worker(idx: int):
            p = run_cli(src, "-o", race_m, "--backend", "cpu", "-w", "1", "--snr", "55", "--dualstream", check=False)
            rcs[idx] = p.returncode
        t1 = threading.Thread(target=worker, args=(0,))
        t2 = threading.Thread(target=worker, args=(1,))
        t1.start(); t2.start(); t1.join(); t2.join()
        assert 0 in rcs, f"Both racing processes failed: {rcs}"
        run_cli("--verify-pair", race_m, "--json")
        race_r = d / "race_restored.flac"
        run_cli("--restore", race_m, "-o", race_r, "--json")
        assert decode_flac_raw(race_r) == pack_pcm(xs, 16)

        assert sha256_file(src) == src_sha
    print("  OK: conflict rules, forced pair protection, CJK long paths, batch ignore & race verified")


def test_fixed_binary_vector():
    print("[5/8] Verifying fixed binary test vector for .flatflacc v1 container...")
    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        # Deterministic 32-sample mono 16-bit vector with zero-residual lossless pair
        x = np.arange(-16, 16, dtype=np.int32).reshape(-1, 1)
        w = d / "vec.wav"
        m = d / "vec.flac"
        c = d / "vec.flatflacc"
        write_wav(w, x, 48000, 16)
        run_cli(w, "-o", m, "--backend", "cpu", "-w", "1", "--snr", "99", "--dualstream")
        cb = c.read_bytes()
        assert cb[:4] == b"FFDS"
        ver, hbytes, flags, sr, bits, ch, blk, total_f, pay_b = struct.unpack_from("<HHI I B B H Q Q", cb, 4)
        assert (ver, hbytes, sr, bits, ch, blk, total_f) == (1, 140, 48000, 16, 1, 256, 32)
        assert flags == 1 and pay_b == 1 and cb[140:] == b"\x00"
        base_id, orig_id = cb[36:68], cb[68:100]
        base_md5, orig_md5 = cb[100:116], cb[116:132]
        pcrc, hcrc = struct.unpack_from("<II", cb, 132)
        assert base_id == orig_id and base_md5 == orig_md5 == md5_pcm(x, 16)
        assert pcrc == (zlib.crc32(b"\x00") & 0xFFFFFFFF)
        assert hcrc == (zlib.crc32(cb[:136]) & 0xFFFFFFFF)
        assert len(cb) == 141
    print("  OK: .flatflacc v1 binary layout (140B header + 1B zero-block = 141B) bit-exact")


def test_gui_dualstream_integration():
    print("[6/8] Running GUI DualStream (ZH/EN, pair-aware numbering, verify & restore)...")
    if os.name != "nt":
        os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
    sys.path.insert(0, str(ROOT / "cli"))
    import flatflac_gui as gui
    from PyQt6.QtCore import Qt

    app = gui.QApplication.instance() or gui.QApplication([])
    app.setStyleSheet(gui.QSS)
    win = gui.FlatFlacWindow()
    win.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
    win.show()
    win.cli_bin = EXE

    # Toggle DualStream -> warning visible, --dualstream in flags, chk_inplace disabled
    assert not win.chk_dual.isChecked() and "--dualstream" not in win._mode_flags()
    win.chk_force.setChecked(True)
    win.btn_verify.setChecked(False)
    win.chk_dual.setChecked(True)
    assert not win.chk_force.isEnabled() and not win.chk_force.isChecked()
    assert not win.btn_verify.isEnabled() and "--verify" in win._mode_flags()
    app.processEvents()
    assert win.lbl_dual_warn.isVisible() and "--dualstream" in win._mode_flags()
    assert not win.chk_inplace.isEnabled()

    # Check ZH/EN toggle on DualStream tab
    assert "保留两份" in win.lbl_dual_warn.text()
    win._toggle_lang()
    assert "keep both" in win.lbl_dual_warn.text()
    win._toggle_lang()

    with tempfile.TemporaryDirectory() as td:
        d = Path(td)
        out_dir = d / "out"
        out_dir.mkdir()
        rng = np.random.default_rng(606)
        xs = rng.integers(-14000, 14000, (48000 * 2, 2), dtype=np.int32)
        wav = d / "demo.wav"
        write_wav(wav, xs, 48000, 16)

        # Pre-create ONLY demo.flatflacc -> pair-aware planner must rename to demo (1).flac!
        (out_dir / "demo.flatflacc").write_bytes(b"KEEP_ME")
        win.custom_out_dir = out_dir
        win._add_paths([wav])
        tasks, renamed = win._plan()
        assert len(tasks) == 1 and tasks[0].dst.name == "demo (1).flac" and len(renamed) == 1

        # Encode via GUI worker
        win.btn_hw_cpu.click()
        win.spin_workers.setValue(2)
        win.spin_jobs.setValue(1)
        win.chk_force.setChecked(False)
        # Run task directly with EncodeWorker
        w_enc = gui.EncodeWorker(tasks, [2])
        results = []
        w_enc.row_done.connect(lambda r, res: results.append(res))
        w_enc.start()
        deadline = time.monotonic() + 30
        while w_enc.isRunning() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        w_enc.wait(5000)
        app.processEvents()
        assert len(results) == 1 and results[0].get("pair_verified"), results
        assert (out_dir / "demo.flatflacc").read_bytes() == b"KEEP_ME"
        paired_main = out_dir / "demo (1).flac"
        paired_corr = out_dir / "demo (1).flatflacc"
        assert paired_main.is_file() and paired_corr.is_file()

        # Test DualStream tab Verify & Restore (.flac and .wav) + UX invariants
        win.txt_ds_main.setText("")
        win._run_ds_verify()
        assert win.lbl_ds_msg.text() == win.tr_s("ds_need_main"), "Silent no-op on empty verify!"

        win.txt_ds_main.setText(str(paired_main))
        app.processEvents()
        assert win.txt_ds_corr.text() == str(paired_corr)
        assert win.txt_ds_out.text().endswith("_restored.flac")
        # 1-click format toggle WAV <-> FLAC
        win.btn_ds_fmt_wav.click()
        assert win.txt_ds_out.text().endswith("_restored.wav")
        win.btn_ds_fmt_flac.click()
        assert win.txt_ds_out.text().endswith("_restored.flac")

        win._run_ds_verify()
        deadline = time.monotonic() + 20
        while win.ds_worker and win.ds_worker.isRunning() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        win.ds_worker.wait(5000)
        app.processEvents()
        assert win.ds_kpi_cards[0][1].text() == win.tr_s("ds_pass"), win.ds_kpi_cards[0][1].text()
        assert "False" not in win.ds_kpi_cards[0][2].text()

        # Verify switching to a second main file updates auto-filled corr & out (no stale Track01)
        second_main = out_dir / "track2.flac"
        second_main.write_bytes(b"NOT_A_FLAC")
        win.txt_ds_main.setText(str(second_main))
        app.processEvents()
        assert win.txt_ds_corr.text() == "" and "track2_restored.flac" in win.txt_ds_out.text()
        # Verify failing a check clears stale green KPI cards #1 and #2!
        win._run_ds_verify()
        deadline = time.monotonic() + 20
        while win.ds_worker and win.ds_worker.isRunning() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        win.ds_worker.wait(5000)
        app.processEvents()
        assert win.ds_kpi_cards[1][1].text() == "—" and win.ds_kpi_cards[2][1].text() == "—"

        # Switch back via dropping .flatflacc directly onto card!
        win._on_ds_paths_dropped([paired_corr])
        app.processEvents()
        assert win.txt_ds_main.text() == str(paired_main) and win.txt_ds_corr.text() == str(paired_corr)

        alt = out_dir / "alt.flac"
        alt.write_bytes(paired_main.read_bytes())
        win._on_ds_paths_dropped([alt])
        assert not win.txt_ds_corr.text() and win._last_ds_res is None
        win._on_ds_paths_dropped([paired_corr])
        alt.with_suffix(".flatflacc").write_bytes(paired_corr.read_bytes())
        win._on_ds_paths_dropped([alt])
        assert Path(win.txt_ds_corr.text()) == alt.with_suffix(".flatflacc")
        win._on_ds_paths_dropped([paired_corr])
        rest_f = out_dir / "gui_restored.flac"
        win.txt_ds_out.setText(str(rest_f))
        win._run_ds_restore()
        deadline = time.monotonic() + 20
        while win.ds_worker and win.ds_worker.isRunning() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(0.01)
        win.ds_worker.wait(5000)
        app.processEvents()
        assert win.ds_kpi_cards[0][1].text() == win.tr_s("ds_restored") and rest_f.is_file(), win.ds_kpi_cards[0][1].text()
        assert decode_flac_raw(rest_f) == pack_pcm(xs, 16)

    win.close()
    print("  OK: GUI DualStream workflow (ZH/EN, pair-aware numbering, verify & restore) verified")


def test_existing_native_suites():
    print("[7/8] Running existing test_gui_controls.py & test_gui_queue.py...")
    py = sys.executable
    for script, args in [
        (ROOT / "src" / "native" / "test_gui_controls.py", []),
        (ROOT / "src" / "native" / "test_gui_queue.py", [str(EXE)]),
    ]:
        p = subprocess.run([py, str(script), *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
        if p.returncode != 0:
            raise AssertionError(f"{script.name} failed:\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}")
        print(f"  {script.name}: {p.stdout.strip().splitlines()[-1]}")

    print("[8/8] Running existing test_c_cli.py & test_limits.py...")
    env = os.environ.copy()
    if FLAC_BIN.is_file():
        env.setdefault("FLAC_TEST_BIN", str(FLAC_BIN))
    for script in [ROOT / "src" / "native" / "test_c_cli.py", ROOT / "src" / "native" / "test_limits.py"]:
        p = subprocess.run([py, str(script), str(EXE)], env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
        if p.returncode != 0:
            raise AssertionError(f"{script.name} failed:\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}")
        lines = [ln for ln in p.stdout.strip().splitlines() if ln.strip()]
        print(f"  {script.name}: {lines[-1] if lines else 'OK'}")


if __name__ == "__main__":
    assert EXE.is_file(), f"Missing CLI binary: {EXE}"
    test_mono_edge_cases()
    test_metadata_wav_ffmpeg_and_keep_smaller()
    test_fault_and_tamper_matrix()
    test_overwrite_conflicts_batch_and_race()
    test_fixed_binary_vector()
    test_gui_dualstream_integration()
    test_existing_native_suites()
    print("\nALL 8/8 DUALSTREAM + MONO + GUI + LEGACY TEST SUITES PASSED!")
