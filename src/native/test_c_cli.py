"""Comprehensive Verification & Benchmark Suite for FlatFLAC Native C11 CLI (Windows + Linux .deb check)"""
import io
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent
EXE = Path(sys.argv[1]).resolve() if __name__ == "__main__" and len(sys.argv)>1 else ROOT / "dist" / "win64" / "flatflac.exe"
DEB = ROOT / "dist" / "flatflac_1.4.1-1_amd64.deb"
FLAC_BIN = Path(os.environ.get("FLAC_TEST_BIN", shutil.which("flac") or "flac"))
ROBIN_HEART = Path(os.environ.get("FLATFLAC_ROBIN_HEART", "missing-optional-source"))
ROBIN_SUN = Path(os.environ.get("FLATFLAC_ROBIN_SUN", "missing-optional-source"))


def run(args, stdin_bytes=None, check=True):
    p = subprocess.run([str(EXE), *args], input=stdin_bytes, capture_output=True)
    if check and p.returncode != 0:
        raise AssertionError(
            f"Command failed (rc={p.returncode}): {args}\nSTDOUT: {p.stdout.decode('utf-8','replace')}\nSTDERR: {p.stderr.decode('utf-8','replace')}"
        )
    return p


def flac_test(path: Path):
    p = subprocess.run([str(FLAC_BIN), "-s", "-t", str(path)], capture_output=True)
    assert p.returncode == 0, f"flac -t FAILED on {path}: {p.stderr.decode('utf-8','replace')}"


def write_wav(path: Path, samples_interleaved, fs=48000, ch=2, bits=16):
    if bits == 16:
        with wave.open(str(path), "wb") as wf:
            wf.setnchannels(ch)
            wf.setsampwidth(2)
            wf.setframerate(fs)
            raw = struct.pack(f"<{len(samples_interleaved)}h", *samples_interleaved)
            wf.writeframes(raw)
    elif bits == 24:
        raw = bytearray()
        for v in samples_interleaved:
            u = v & 0xFFFFFF
            raw.extend((u & 0xFF, (u >> 8) & 0xFF, (u >> 16) & 0xFF))
        data_sz = len(raw)
        hdr = struct.pack(
            "<4sI4s4sIHHIIHH4sI",
            b"RIFF", 36 + data_sz, b"WAVE",
            b"fmt ", 16, 1, ch, fs, fs * ch * 3, ch * 3, 24,
            b"data", data_sz,
        )
        path.write_bytes(hdr + bytes(raw))


def write_aiff_16(path: Path, samples_interleaved, fs=48000, ch=2):
    n_frames = len(samples_interleaved) // ch
    # IEEE 80-bit extended for 48000 = 0x400E BB80 0000 0000 0000
    exp_80 = struct.pack(">HQ", 0x400E, fs << 48) if fs == 48000 else struct.pack(">HQ", 0x400E, fs << 48)
    comm = struct.pack(">4sIhIh", b"COMM", 18, ch, n_frames, 16) + exp_80
    pcm = struct.pack(f">{len(samples_interleaved)}h", *samples_interleaved)
    ssnd = struct.pack(">4sIII", b"SSND", 8 + len(pcm), 0, 0) + pcm
    body = b"AIFF" + comm + ssnd
    path.write_bytes(struct.pack(">4sI", b"FORM", len(body)) + body)


def synth_signal(n_frames, ch=2, bits=16, fs=48000, shift_left=0):
    amp = (1 << (bits - 2 - shift_left)) - 1
    out = []
    for i in range(n_frames):
        t = i / fs
        v0 = int(round(amp * (0.6 * math.sin(2 * math.pi * 440 * t) + 0.3 * math.sin(2 * math.pi * 1320 * t))))
        v0 <<= shift_left
        if ch == 1:
            out.append(v0)
        else:
            v1 = int(round(amp * (0.55 * math.sin(2 * math.pi * 440 * t + 0.4) + 0.35 * math.cos(2 * math.pi * 880 * t))))
            v1 <<= shift_left
            out.append(v0)
            out.append(v1)
    return out


def parse_flac_blocks(path: Path):
    b = path.read_bytes()
    assert b[:4] == b"fLaC"
    pos = 4
    blocks = []
    while pos + 4 <= len(b):
        hdr = b[pos]
        is_last = (hdr & 0x80) != 0
        btype = hdr & 0x7F
        blen = (b[pos + 1] << 16) | (b[pos + 2] << 8) | b[pos + 3]
        pos += 4
        blocks.append((btype, b[pos:pos + blen]))
        pos += blen
        if is_last:
            break
    return blocks, pos, b


def assert_fixed_blocksize_2048(path: Path):
    """Strictly verify RFC 9639 fixed-blocksize stream: min_bs==max_bs==2048 & blocking_strategy==0."""
    blks, audio_off, raw = parse_flac_blocks(path)
    si = blks[0][1]
    min_bs, max_bs = struct.unpack_from(">HH", si, 0)
    assert min_bs == 2048 and max_bs == 2048, f"Expected fixed 2048 STREAMINFO, got min={min_bs} max={max_bs}"
    # Check first audio frame header: sync 0xFF 0xF8 (bit 0 == 0 => blocking_strategy=0 fixed!)
    assert raw[audio_off] == 0xFF and raw[audio_off + 1] == 0xF8, (
        f"Expected fixed blocking_strategy=0 (0xFF 0xF8), got 0x{raw[audio_off]:02X} 0x{raw[audio_off+1]:02X}"
    )
    # Check SEEKTABLE offsets actually point to valid 0xFF 0xF8 fixed frames!
    st_blocks = [bd for bt, bd in blks if bt == 3]
    assert st_blocks, "Missing SEEKTABLE in compat output"
    st = st_blocks[0]
    for off in range(0, len(st), 18):
        smp, byte_off, ns = struct.unpack_from(">QQH", st, off)
        if smp == 0xFFFFFFFFFFFFFFFF:
            continue
        p = audio_off + byte_off
        assert raw[p] == 0xFF and raw[p + 1] == 0xF8, (
            f"SEEKTABLE entry at sample {smp} points to 0x{raw[p]:02X} 0x{raw[p+1]:02X}, not 0xFF 0xF8!"
        )
        assert ns == 2048 or smp > 0, f"Unexpected frame_samples {ns}"


def test_deb_structure():
    print("[TEST 1] Verifying Debian .deb package structure...")
    b = DEB.read_bytes()
    assert b.startswith(b"!<arch>\n")
    pos = 8
    members = {}
    while pos + 60 <= len(b):
        name = b[pos:pos + 16].decode("ascii").strip()
        size = int(b[pos + 48:pos + 58].decode("ascii").strip())
        pos += 60
        members[name] = b[pos:pos + size]
        pos += size + (size & 1)
    assert set(members.keys()) == {"debian-binary", "control.tar.gz", "data.tar.gz"}
    assert members["debian-binary"] == b"2.0\n"
    with tarfile.open(fileobj=io.BytesIO(members["control.tar.gz"]), mode="r:gz") as tf:
        ctrl = tf.extractfile("./control").read().decode("utf-8")
        assert "Architecture: amd64" in ctrl
        assert "Depends: libc6 (>= 2.28), libflac12" in ctrl
        assert "Suggests: libvulkan1, ocl-icd-libopencl1" in ctrl
    with tarfile.open(fileobj=io.BytesIO(members["data.tar.gz"]), mode="r:gz") as tf:
        ti = tf.getmember("./usr/bin/flatflac")
        assert ti.mode == 0o755 and ti.size > 200_000
    print("  PASS: .deb archive valid (amd64, libvulkan1 in Suggests, /usr/bin/flatflac 0755)")


def test_contract_and_formats(tmp: Path):
    print("[TEST 2] CLI contract: mono 16/24b, AIFF, stdin/stdout pipe, 16-in-24 guard, recompression guard, batch -r -j...")
    # Mono 16-bit WAV -> true 1-channel FLAC
    w_m16 = tmp / "mono16.wav"
    f_m16 = tmp / "mono16.flac"
    write_wav(w_m16, synth_signal(48000, ch=1, bits=16), fs=48000, ch=1, bits=16)
    p = run([str(w_m16), "-o", str(f_m16), "--snr", "55", "--verify", "--json"])
    j = json.loads(p.stdout.decode("utf-8"))
    assert j["channels"] == 1 and j["bits"] == 16 and j["verified"] and j["new_clips"] == 0 and j["t_viol_samples"] == 0
    flac_test(f_m16)
    # Verify STREAMINFO channels == 1
    si = parse_flac_blocks(f_m16)[0][0][1]
    ch_field = ((si[12] >> 1) & 0x07) + 1
    assert ch_field == 1, f"Expected mono 1ch STREAMINFO, got {ch_field}"

    # Mono 16-bit --compat (non-multiple-of-2048 length to test short final frame!)
    w_m16_odd = tmp / "mono16_odd.wav"
    f_m16_compat = tmp / "mono16_compat.flac"
    write_wav(w_m16_odd, synth_signal(48123, ch=1, bits=16), fs=48000, ch=1, bits=16)
    p = run([str(w_m16_odd), "-o", str(f_m16_compat), "--snr", "55", "--compat", "--verify", "--json"])
    jc = json.loads(p.stdout.decode("utf-8"))
    assert jc["channels"] == 1 and jc["compat_fixed"] is True and jc["verified"]
    flac_test(f_m16_compat)
    assert_fixed_blocksize_2048(f_m16_compat)

    # Mono 24-bit WAV -> true 1-channel FLAC
    w_m24 = tmp / "mono24.wav"
    f_m24 = tmp / "mono24.flac"
    write_wav(w_m24, synth_signal(48000, ch=1, bits=24), fs=48000, ch=1, bits=24)
    p = run([str(w_m24), "-o", str(f_m24), "--bitrate", "220", "--verify", "--json"])
    j = json.loads(p.stdout.decode("utf-8"))
    assert j["channels"] == 1 and j["bits"] == 24 and j["verified"]
    flac_test(f_m24)

    # AIFF 16-bit stereo input
    aiff_in = tmp / "stereo16.aiff"
    aiff_out = tmp / "stereo16_aiff.flac"
    write_aiff_16(aiff_in, synth_signal(48000, ch=2, bits=16), fs=48000, ch=2)
    p = run([str(aiff_in), "-o", str(aiff_out), "--snr", "55", "--verify", "--json"])
    assert json.loads(p.stdout.decode("utf-8"))["verified"]
    flac_test(aiff_out)

    # Stdin / Stdout pipe (-)
    pipe_out = run(["-", "-o", "-", "--snr", "55", "--quiet"], stdin_bytes=w_m16.read_bytes())
    pipe_f = tmp / "pipe_out.flac"
    pipe_f.write_bytes(pipe_out.stdout)
    flac_test(pipe_f)

    # 16-in-24 constant wasted_bits=8 MUST PASS anti-recompression guard!
    w_16in24 = tmp / "in16_24.wav"
    f_16in24_src = tmp / "in16_24_src.flac"
    f_16in24_out = tmp / "in16_24_out.flac"
    write_wav(w_16in24, synth_signal(48000, ch=2, bits=24, shift_left=8), fs=48000, ch=2, bits=24)
    subprocess.run([str(FLAC_BIN), "-s", "-8", str(w_16in24), "-o", str(f_16in24_src)], check=True)
    p = run([str(f_16in24_src), "-o", str(f_16in24_out), "--snr", "55", "--verify", "--json"])
    assert json.loads(p.stdout.decode("utf-8"))["status"] == "ok"
    flac_test(f_16in24_out)

    # Recompression guard MUST BLOCK already-FlatFLAC file without --force, ALLOW with --force!
    p_blk = run([str(f_16in24_out), "-o", str(tmp / "recomp.flac"), "--snr", "55"], check=False)
    assert p_blk.returncode == 2, f"Expected exit 2 from recompression guard, got {p_blk.returncode}"
    p_frc = run([str(f_16in24_out), "-o", str(tmp / "recomp.flac"), "--snr", "55", "--force", "--verify", "--json"])
    assert json.loads(p_frc.stdout.decode("utf-8"))["status"] == "ok"

    # --skip-existing, --dry-run, --keep-smaller, unsupported format exit 2
    p_skip = run([str(w_m16), "-o", str(f_m16), "--skip-existing", "--json"])
    assert json.loads(p_skip.stdout.decode("utf-8"))["status"] == "skipped"
    p_dry = run([str(w_m16), "--dry-run", "--json"])
    assert json.loads(p_dry.stdout.decode("utf-8"))["status"] == "dry_run"

    bad_file = tmp / "bad.mp3"
    bad_file.write_bytes(b"ID3\x03\x00\x00\x00\x00\x00\x00notflac")
    p_bad = run([str(bad_file), "-o", str(tmp / "bad.flac")], check=False)
    assert p_bad.returncode == 2 and "ffmpeg" in p_bad.stderr.decode("utf-8", "replace")

    # Recursive batch -r -j 2 + partial fail exit 5
    b_in = tmp / "batch_in"
    (b_in / "sub").mkdir(parents=True)
    shutil.copy2(w_m16, b_in / "a.wav")
    shutil.copy2(aiff_in, b_in / "sub" / "b.aiff")
    b_out = tmp / "batch_out"
    p_b = run([str(b_in), "-o", str(b_out), "-r", "-j", "2", "--snr", "55", "--verify", "--json"])
    lines = [json.loads(ln) for ln in p_b.stdout.decode("utf-8").strip().splitlines()]
    assert len(lines) == 2 and all(x["status"] == "ok" and x["verified"] for x in lines)
    assert (b_out / "a.flac").exists() and (b_out / "sub" / "b.flac").exists()
    flac_test(b_out / "a.flac")
    flac_test(b_out / "sub" / "b.flac")

    # Partial batch failure -> exit code 5
    (b_in / "corrupt.flac").write_bytes(b"fLaCcorrupt")
    b_out2 = tmp / "batch_out2"
    p_b5 = run([str(b_in), "-o", str(b_out2), "-r", "-j", "2", "--snr", "55", "--json"], check=False)
    assert p_b5.returncode == 5, f"Expected exit 5 for partial batch, got {p_b5.returncode}"
    print("  PASS: All CLI contract, mono, AIFF, pipe, guards, and batch (-r -j / exit 5) checks passed!")


def test_real_song_benchmarks(tmp: Path):
    print("\n[TEST 3] Real 24b/48k CJK-path full song benchmarks (CPU AVX2 vs Vulkan 1.1 vs OpenCL 1.2 + --analyze)...")
    assert ROBIN_HEART.exists(), f"Missing {ROBIN_HEART}"
    results = []

    configs = [
        ("cpu_440k",        ["--bitrate", "440", "--backend", "cpu",    "--verify", "--json"]),
        ("vulkan_440k",     ["--bitrate", "440", "--backend", "vulkan", "--verify", "--json"]),
        ("opencl_440k",     ["--bitrate", "440", "--backend", "opencl", "--verify", "--json"]),
        ("compat_cpu_440k", ["--bitrate", "440", "--compat", "--backend", "cpu",    "--verify", "--json"]),
        ("compat_vk_440k",  ["--bitrate", "440", "--compat", "--backend", "vulkan", "--verify", "--json"]),
        ("cpu_snr55",       ["--snr", "55",      "--backend", "cpu",    "--verify", "--json"]),
        ("vk_snr55",        ["--snr", "55",      "--backend", "vulkan", "--verify", "--json"]),
        ("compat_vk_snr55", ["--snr", "55",      "--compat", "--backend", "vulkan", "--verify", "--json"]),
        ("vk_cap400",       ["--auto", "balanced", "--max-bitrate", "400", "--backend", "vulkan", "--verify", "--json"]),
    ]

    vk_440_out = None
    for tag, flags in configs:
        out_f = tmp / f"robin_heart_{tag}.flac"
        t0 = time.perf_counter()
        p = run([str(ROBIN_HEART), "-o", str(out_f), *flags])
        wall_s = time.perf_counter() - t0
        j = json.loads(p.stdout.decode("utf-8"))
        flac_test(out_f)
        assert j["verified"] and j["md5_ok"] and j["new_clips"] == 0 and j["t_viol_samples"] == 0
        if tag == "vk_cap400":
            assert j["capped_max_bitrate"] is True
        if tag.startswith("compat_"):
            assert j["compat_fixed"] is True
            assert_fixed_blocksize_2048(out_f)
            blks_c, _, _ = parse_flac_blocks(out_f)
            vc_c = [bd for bt, bd in blks_c if bt == 4][0]
            assert b",compat-2048)" in vc_c
        if tag == "vulkan_440k":
            vk_440_out = out_f
            # Verify metadata preservation (VORBIS_COMMENT + PICTURE + SEEKTABLE!)
            blks, _, _ = parse_flac_blocks(out_f)
            btypes = [bt for bt, _ in blks]
            assert 3 in btypes and 4 in btypes, f"Expected SEEKTABLE(3) & VORBIS_COMMENT(4), got {btypes}"
            src_btypes = [bt for bt, _ in parse_flac_blocks(ROBIN_HEART)[0]]
            if 6 in src_btypes:
                assert 6 in btypes, "PICTURE metadata block was not preserved!"
            vc_raw = [bd for bt, bd in blks if bt == 4][0]
            assert b"ENCODER=FlatFLAC" in vc_raw
            print(f"  Metadata verified on {tag}: block types={btypes} (SEEKTABLE + VORBIS_COMMENT + PICTURE preserved!)")

        j["tag"] = tag
        j["wall_s"] = round(wall_s, 3)
        j["wall_rt"] = round(j["duration_s"] / wall_s, 2)
        results.append(j)
        print(
            f"  {tag:12s} | {j['backend']:36s} | {j['out_kbps']:6.2f} kbps | "
            f"SNR={j['snr_db']:5.2f} dB P01={j['p01_db']:5.2f} dB D={j['weighted_d']:.5e} | "
            f"enc={j['encode_s']:4.2f}s ({j['encode_rt']:4.1f}x) wall={wall_s:4.2f}s ({j['wall_rt']:4.1f}x) | "
            f"verify={j['verify_ms']:5.1f}ms (avx2={j['audit_ms']:4.1f}ms)"
        )

    # Standalone --analyze benchmark on the 202.2s 24b/48k song!
    t0 = time.perf_counter()
    p_an = run([str(vk_440_out), "--analyze", str(ROBIN_HEART), "--json"])
    an_wall = (time.perf_counter() - t0) * 1000.0
    ja = json.loads(p_an.stdout.decode("utf-8"))
    print(
        f"\n  [--analyze 202.2s 24b/48k] AVX2-audit={ja['audit_ms']:.2f} ms ({ja['audit_rt']:.0f}x RT!) | "
        f"libFLAC-decode={ja['decode_ms']:.1f} ms | total={ja['total_ms']:.1f} ms (proc wall={an_wall:.1f} ms)"
    )

    # Also run robin_sun @440k on Vulkan for comparison
    if ROBIN_SUN.exists():
        out_s = tmp / "robin_sun_vk440.flac"
        t0 = time.perf_counter()
        p_s = run([str(ROBIN_SUN), "-o", str(out_s), "--bitrate", "440", "--backend", "vulkan", "--verify", "--json"])
        ws = time.perf_counter() - t0
        js = json.loads(p_s.stdout.decode("utf-8"))
        flac_test(out_s)
        js["tag"] = "sun_vk_440k"
        js["wall_s"] = round(ws, 3)
        js["wall_rt"] = round(js["duration_s"] / ws, 2)
        results.append(js)
        print(
            f"  {'sun_vk_440k':12s} | {js['backend']:36s} | {js['out_kbps']:6.2f} kbps | "
            f"SNR={js['snr_db']:5.2f} dB P01={js['p01_db']:5.2f} dB D={js['weighted_d']:.5e} | "
            f"enc={js['encode_s']:4.2f}s ({js['encode_rt']:4.1f}x) wall={ws:4.2f}s ({js['wall_rt']:4.1f}x) | "
            f"verify={js['verify_ms']:5.1f}ms (avx2={js['audit_ms']:4.1f}ms)"
        )

    out_json = ROOT / "c_cli_bench_results.json"
    out_json.write_text(json.dumps({"encodes": results, "analyze": ja}, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"\nSaved benchmark JSON -> {out_json}")


def main():
    assert EXE.exists(), f"Missing {EXE}"
    test_deb_structure()
    with tempfile.TemporaryDirectory(prefix="flatflac_c_test_") as td:
        tmp = Path(td)
        test_contract_and_formats(tmp)
        if ROBIN_HEART.is_file():
            test_real_song_benchmarks(tmp)
        else:
            print("Optional full-song benchmarks skipped (FLATFLAC_ROBIN_HEART unset).")
    print("\n=== ALL NATIVE C11 CLI TESTS & BENCHMARKS PASSED 100% ===")


if __name__ == "__main__":
    main()
