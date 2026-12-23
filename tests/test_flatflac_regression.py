"""Lightweight synthetic regression tests for FlatFLAC (no private audio, runs in a few seconds)."""
from __future__ import annotations

import hashlib
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from unittest import mock

import numpy as np
import soundfile as sf

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))
if str(REPO_ROOT / "cli") not in sys.path:
    sys.path.insert(0, str(REPO_ROOT / "cli"))

import flatflac as cli_mod  # noqa: E402
from src.flac_meta import (  # noqa: E402
    BLOCK_APPLICATION,
    BLOCK_PICTURE,
    BLOCK_SEEKTABLE,
    BLOCK_VORBIS_COMMENT,
    decode_vorbis_comment,
    detect_recompression,
    encode_vorbis_comment,
    inject_metadata,
    parse_flac_metadata_blocks,
    read_flac_metadata_file,
)
from src.flac_pack import assemble, packets  # noqa: E402
from src.v11_engine import create_backend  # noqa: E402


def _make_synthetic_pcm(
    n_samples: int,
    fs: int,
    bits: int,
    channels: int = 2,
    seed: int = 42,
) -> np.ndarray:
    """Generate a multi-dynamic synthetic signal (quiet + mid + loud) in exact integer PCM."""
    rng = np.random.default_rng(seed)
    t = np.arange(n_samples, dtype=np.float64) / fs
    # Dynamic envelope spanning 3 distinct levels so frame shifts vary naturally under RDO
    env = np.ones(n_samples, dtype=np.float64)
    env[: n_samples // 3] = 0.04
    env[n_samples // 3 : 2 * n_samples // 3] = 0.28
    env[2 * n_samples // 3 :] = 0.72

    base = (
        0.55 * np.sin(2.0 * np.pi * 440.0 * t)
        + 0.25 * np.sin(2.0 * np.pi * 1320.0 * t + 0.3)
        + 0.12 * np.sin(2.0 * np.pi * 3520.0 * t + 0.9)
        + rng.normal(0.0, 0.06, n_samples)
    ) * env

    scale = float((1 << (bits - 1)) - 1)
    if channels == 1:
        x = np.clip(np.round(base * scale), -(1 << (bits - 1)), (1 << (bits - 1)) - 1)
        return x.astype(np.int32)[:, None]

    side = (0.18 * np.sin(2.0 * np.pi * 660.0 * t) + rng.normal(0.0, 0.03, n_samples)) * env
    l = np.clip(np.round((base + side) * scale), -(1 << (bits - 1)), (1 << (bits - 1)) - 1)
    r = np.clip(np.round((base - side) * scale), -(1 << (bits - 1)), (1 << (bits - 1)) - 1)
    return np.stack([l, r], axis=1).astype(np.int32)


def _write_pcm_flac(path: Path, x: np.ndarray, fs: int, bits: int) -> None:
    """Write exact integer PCM array (shape [N, C], range [-2^(b-1), 2^(b-1)-1]) to FLAC."""
    h, frames = packets(x, fs, bits, 1, block=4096)
    buf = assemble(x, bits, h, frames)
    path.write_bytes(buf)


def _run_cli(args: list[str], stdin_bytes: bytes | None = None) -> subprocess.CompletedProcess:
    env = os.environ.copy()
    pp = [str(REPO_ROOT)]
    if env.get("PYTHONPATH"):
        pp.append(env["PYTHONPATH"])
    env["PYTHONPATH"] = os.pathsep.join(pp)
    cli_script = REPO_ROOT / "cli" / "flatflac.py"
    if not cli_script.exists():
        cli_script = REPO_ROOT / "flatflac.py"
    return subprocess.run(
        [sys.executable, "-X", "utf8", str(cli_script), *args],
        input=stdin_bytes,
        capture_output=True,
        env=env,
    )


def _verify_flac_t(path: Path) -> None:
    verifier = cli_mod._find_flac_verifier()
    subprocess.run([verifier, "-s", "-t", str(path)], check=True)


class FlatFLACRegressionTests(unittest.TestCase):
    def test_01_flac_pack_assemble_md5_and_flac_t(self) -> None:
        """Verify flac_pack.assemble() produces valid RFC 9639 streams with exact PCM MD5."""
        with tempfile.TemporaryDirectory(prefix="ff-test-pack-") as td:
            T = Path(td)
            for bits, fs, ch in [(16, 44100, 2), (24, 48000, 2), (16, 44100, 1), (16, 96000, 1), (24, 96000, 2)]:
                x = _make_synthetic_pcm(fs + 317, fs, bits, channels=ch, seed=bits + ch)
                h, frames = packets(x, fs, bits, 1, block=2048)
                buf = assemble(x, bits, h, frames)
                out = T / f"pack_{bits}b_{ch}ch.flac"
                out.write_bytes(buf)

                # 1. Standard flac -t compliance
                _verify_flac_t(out)

                # 2. Exact STREAMINFO MD5 verification (bytes 18..34 of 34-byte STREAMINFO payload)
                blocks, _ = parse_flac_metadata_blocks(buf)
                streaminfo = blocks[0][1]
                embedded_md5 = streaminfo[18:34]
                if bits == 16:
                    raw = np.ascontiguousarray(x.astype("<i2")).tobytes()
                else:
                    raw = np.ascontiguousarray(x.astype("<i4")).view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
                expected_md5 = hashlib.md5(raw).digest()
                self.assertEqual(embedded_md5, expected_md5)

                # 3. Decoded PCM exact parity
                dec, dec_fs = sf.read(str(out), dtype="int32", always_2d=True)
                self.assertEqual(dec_fs, fs)
                self.assertTrue(np.array_equal(dec >> (32 - bits), x))

    def test_02_metadata_preservation_and_rebuilt_seektable(self) -> None:
        """Verify VORBIS_COMMENT, PICTURE, APPLICATION, ENCODER/ENCODER_ORIG, and SEEKTABLE sync offsets."""
        with tempfile.TemporaryDirectory(prefix="ff-test-meta-") as td:
            T = Path(td)
            fs, bits = 44100, 16
            x = _make_synthetic_pcm(fs * 2 + 512, fs, bits, channels=2, seed=101)
            raw_flac = T / "base.flac"
            _write_pcm_flac(raw_flac, x, fs, bits)

            # Build source FLAC containing VORBIS_COMMENT + synthetic PICTURE + APPLICATION
            vc_payload = encode_vorbis_comment(
                "TestVendor 1.0",
                [
                    "TITLE=Synthetic Metadata Track",
                    "REPLAYGAIN_TRACK_GAIN=-6.25 dB",
                    "ENCODER=OriginalRipper 2.0",
                ],
            )
            png_bytes = b"\x89PNG\r\n\x1a\nFAKEPNGDATA"
            mime = b"image/png"
            fake_pic = (
                struct.pack(">II", 3, len(mime))
                + mime
                + struct.pack(">IIIIII", 0, 1, 1, 24, 0, len(png_bytes))
                + png_bytes
            )
            fake_app = b"TESTapplication-payload-v112"
            src_blocks = [
                (0, b"\x00" * 34),
                (BLOCK_VORBIS_COMMENT, vc_payload),
                (BLOCK_PICTURE, fake_pic),
                (BLOCK_APPLICATION, fake_app),
            ]
            tagged_bytes = inject_metadata(raw_flac.read_bytes(), src_blocks, copy_metadata=True, encoder_tag=None)
            src_flac = T / "tagged_src.flac"
            src_flac.write_bytes(tagged_bytes)
            _verify_flac_t(src_flac)

            dst_flac = T / "tagged_out.flac"
            r = _run_cli([str(src_flac), "-o", str(dst_flac), "--auto", "balanced", "--backend", "cpu", "--json"])
            self.assertEqual(r.returncode, 0, r.stderr.decode("utf-8", "replace"))
            j = json.loads(r.stdout.decode("utf-8"))
            self.assertTrue(j["metadata_copied"])
            _verify_flac_t(dst_flac)

            dst_bytes = dst_flac.read_bytes()
            dst_blocks, audio_offset = parse_flac_metadata_blocks(dst_bytes)
            by_type = {}
            for bt, payload in dst_blocks:
                by_type.setdefault(bt, []).append(payload)

            # PICTURE & APPLICATION preserved verbatim
            self.assertEqual(by_type.get(BLOCK_PICTURE), [fake_pic])
            self.assertEqual(by_type.get(BLOCK_APPLICATION), [fake_app])

            # VORBIS_COMMENT preserves tags + ENCODER_ORIG + new ENCODER
            _, comments = decode_vorbis_comment(by_type[BLOCK_VORBIS_COMMENT][0])
            self.assertIn("TITLE=Synthetic Metadata Track", comments)
            self.assertIn("REPLAYGAIN_TRACK_GAIN=-6.25 dB", comments)
            self.assertIn("ENCODER_ORIG=OriginalRipper 2.0", comments)
            self.assertTrue(any(c.startswith(f"ENCODER=FlatFLAC {cli_mod.VERSION}") for c in comments), comments)

            # Rebuilt SEEKTABLE offsets point directly to valid FLAC frame sync headers (0xFF 0xF8/0xF9)
            self.assertIn(BLOCK_SEEKTABLE, by_type)
            seek_raw = by_type[BLOCK_SEEKTABLE][0]
            self.assertGreater(len(seek_raw), 0)
            self.assertEqual(len(seek_raw) % 18, 0)
            for off in range(0, len(seek_raw), 18):
                sample_num, byte_off, num_samples = struct.unpack_from(">QQH", seek_raw, off)
                self.assertGreater(num_samples, 0)
                sync = dst_bytes[audio_offset + byte_off : audio_offset + byte_off + 2]
                self.assertEqual(sync[0], 0xFF, f"Invalid frame sync at sample {sample_num}")
                self.assertIn(sync[1] & 0xFE, (0xF8,), f"Invalid frame sync byte 2 at sample {sample_num}")

    def test_03_recompression_guard_constant_vs_varying_wasted_bits(self) -> None:
        """Constant 16-in-24 / 20-in-24 wasted_bits must NOT trigger; varying wasted_bits & tags must trigger."""
        with tempfile.TemporaryDirectory(prefix="ff-test-guard-") as td:
            T = Path(td)
            fs = 44100
            n = 2048 * 16  # 16 active frames

            # 3a. Genuine 16-bit master padded into 24-bit container (constant wasted_bits == 8)
            x16 = _make_synthetic_pcm(n, fs, 16, channels=2, seed=7)
            x_16in24 = (x16.astype(np.int32) << 8)
            self.assertIsNone(detect_recompression([], x_16in24, 24))
            p_16in24 = T / "lossless_16in24.flac"
            _write_pcm_flac(p_16in24, x_16in24, fs, 24)
            out_16in24 = T / "out_16in24.flac"
            r_ok = _run_cli([str(p_16in24), "-o", str(out_16in24), "--auto", "balanced", "--backend", "cpu", "--json"])
            self.assertEqual(r_ok.returncode, 0, r_ok.stderr.decode("utf-8", "replace"))
            _verify_flac_t(out_16in24)

            # 3b. Genuine 20-bit master padded into 24-bit container (constant wasted_bits == 4)
            x20 = _make_synthetic_pcm(n, fs, 20, channels=2, seed=8)
            x_20in24 = (x20.astype(np.int32) << 4)
            self.assertIsNone(detect_recompression([], x_20in24, 24))

            # 3c. Varying wasted_bits across frames WITHOUT metadata tag -> MUST block (exit 2)
            x_var = x16.copy()
            for i in range(16):
                shift = 2 + (i % 3)  # varying shifts {2, 3, 4} -> min_wb != max_wb
                x_var[i * 2048 : (i + 1) * 2048] = (x_var[i * 2048 : (i + 1) * 2048] >> shift) << shift
            warn = detect_recompression([], x_var, 16)
            self.assertIsNotNone(warn)
            self.assertIn("wasted_bits", warn)
            p_var = T / "stripped_lossy.flac"
            _write_pcm_flac(p_var, x_var, fs, 16)
            r_blk = _run_cli([str(p_var), "-o", str(T / "recomp_blocked.flac"), "--auto", "balanced", "--backend", "cpu"])
            self.assertEqual(r_blk.returncode, 2)
            self.assertIn(b"wasted_bits", r_blk.stderr)

            # 3d. --force overrides recompression guard cleanly
            out_forced = T / "recomp_forced.flac"
            r_frc = _run_cli([str(p_var), "-o", str(out_forced), "--auto", "balanced", "--backend", "cpu", "--force"])
            self.assertEqual(r_frc.returncode, 0, r_frc.stderr.decode("utf-8", "replace"))
            _verify_flac_t(out_forced)

            # 3e. Tagged FlatFLAC output triggers tag-based guard
            r_tag = _run_cli([str(out_16in24), "-o", str(T / "recomp_tag.flac"), "--auto", "balanced", "--backend", "cpu"])
            self.assertEqual(r_tag.returncode, 2)
            self.assertIn(b"Recompression guard", r_tag.stderr)

    def test_04_cli_contract_pipes_flags_and_exit_codes(self) -> None:
        """Verify --dry-run, --keep-smaller, --max-bitrate, --json, '-' pipes, and exit codes 0 / 2 / 5."""
        with tempfile.TemporaryDirectory(prefix="ff-test-cli-") as td:
            T = Path(td)
            fs = 44100
            x = _make_synthetic_pcm(fs * 2, fs, 16, channels=2, seed=19)
            src = T / "synth.flac"
            _write_pcm_flac(src, x, fs, 16)

            # --dry-run (exit 0, output not created)
            dry_out = T / "never_created.flac"
            r_dry = _run_cli([str(src), "-o", str(dry_out), "--auto", "balanced", "--dry-run", "--json"])
            self.assertEqual(r_dry.returncode, 0)
            self.assertFalse(dry_out.exists())
            self.assertEqual(json.loads(r_dry.stdout.decode())["status"], "dry_run")

            # --keep-smaller (unattainable high SNR triggers lossless copy of original)
            ks_out = T / "keepsmall.flac"
            r_ks = _run_cli([str(src), "-o", str(ks_out), "--snr", "120", "--keep-smaller", "--backend", "cpu", "--json"])
            self.assertEqual(r_ks.returncode, 0, r_ks.stderr.decode("utf-8", "replace"))
            j_ks = json.loads(r_ks.stdout.decode())
            self.assertEqual(j_ks["reason"], "kept_smaller_original")
            self.assertEqual(ks_out.read_bytes(), src.read_bytes())

            # --max-bitrate cap with --snr
            cap_out = T / "capped.flac"
            r_cap = _run_cli([str(src), "-o", str(cap_out), "--snr", "70", "--max-bitrate", "420", "--backend", "cpu", "--json"])
            self.assertEqual(r_cap.returncode, 0, r_cap.stderr.decode("utf-8", "replace"))
            j_cap = json.loads(r_cap.stdout.decode())
            self.assertLessEqual(j_cap["kbps"], 420.0)
            self.assertTrue(j_cap["capped_by_max_bitrate"])
            _verify_flac_t(cap_out)

            # Stdin -> file & file -> stdout pipes ('-')
            stdin_out = T / "from_stdin.flac"
            r_in = _run_cli(["-", "-o", str(stdin_out), "--auto", "balanced", "--backend", "cpu", "--json"], stdin_bytes=src.read_bytes())
            self.assertEqual(r_in.returncode, 0, r_in.stderr.decode("utf-8", "replace"))
            _verify_flac_t(stdin_out)

            r_out = _run_cli([str(src), "-", "--auto", "balanced", "--backend", "cpu"])
            self.assertEqual(r_out.returncode, 0, r_out.stderr.decode("utf-8", "replace"))
            self.assertEqual(r_out.stdout[:4], b"fLaC")
            pipe_out = T / "from_stdout.flac"
            pipe_out.write_bytes(r_out.stdout)
            _verify_flac_t(pipe_out)

            # Exit code 2 on unsupported 192 kHz input + ffmpeg hint
            bad192 = T / "bad_192k.wav"
            sf.write(str(bad192), np.zeros((4800, 2), dtype=np.int16), 192000, subtype="PCM_16")
            r_bad = _run_cli([str(bad192), "-o", str(T / "bad192.flac"), "--auto", "balanced"])
            self.assertEqual(r_bad.returncode, 2)
            self.assertIn(b"ffmpeg -i", r_bad.stderr)

            # Exit code 5 on partial batch failure (1 valid + 1 invalid 192 kHz)
            b_in = T / "batch_in"
            b_out = T / "batch_out"
            b_in.mkdir()
            shutil.copy2(src, b_in / "01_ok.flac")
            shutil.copy2(bad192, b_in / "02_bad.wav")
            r_b = _run_cli([str(b_in), "-o", str(b_out), "-j", "2", "--auto", "balanced", "--backend", "cpu", "--json"])
            self.assertEqual(r_b.returncode, 5, r_b.stderr.decode("utf-8", "replace"))
            recs = [json.loads(ln) for ln in r_b.stdout.decode("utf-8").strip().splitlines()]
            self.assertEqual(len(recs), 2)
            self.assertEqual(sum(x["status"] == "ok" for x in recs), 1)
            self.assertEqual(sum(x["status"] == "error" for x in recs), 1)
            _verify_flac_t(b_out / "01_ok.flac")

    def test_05_no_gpu_refine_snr_fallback_chain(self) -> None:
        """Mock post-decode SNR failure under --no-gpu-refine and verify automatic fallback chain."""
        with tempfile.TemporaryDirectory(prefix="ff-test-fb-") as td:
            T = Path(td)
            fs, bits = 44100, 16
            x = _make_synthetic_pcm(fs, fs, bits, channels=2, seed=31)
            src = T / "fb_src.flac"
            _write_pcm_flac(src, x, fs, bits)
            valid_buf = src.read_bytes()

            def _make_args(out_path: Path):
                p = cli_mod.build_parser()
                return p.parse_args([str(src), "-o", str(out_path), "--snr", "55", "--backend", "vulkan", "--no-gpu-refine", "--no-metadata", "--no-encoder-tag"])

            # Case A: --no-gpu-refine fails -> succeeds on --gpu-refine retry
            calls_a: list[tuple[str, bool]] = []

            def fake_enc_a(x_in, fs_in, b_in, **kw):
                calls_a.append((kw["backend_name"], kw["gpu_refine"]))
                return valid_buf, {
                    "backend": kw["backend_name"],
                    "device_name": "MockGPU",
                    "gpu_refine": kw["gpu_refine"],
                    "reason": "flatflac",
                    "capped_by_max_bitrate": False,
                    "probes": 1,
                    "libflac_passes": 1,
                    "frame_lengths": [len(valid_buf)],
                    "block_size": 2048,
                }

            scores_a = iter([
                {"exact": False, "snr_db": 54.40, "p01_db": 45.0, "p10_db": 49.0},
                {"exact": False, "snr_db": 55.02, "p01_db": 46.0, "p10_db": 50.0},
            ])
            err_a = io.StringIO()
            out_a = T / "fb_a.flac"
            with mock.patch.object(cli_mod, "encode_v11", side_effect=fake_enc_a), \
                 mock.patch.object(cli_mod, "_score_decoded", side_effect=lambda *a, **k: next(scores_a)), \
                 redirect_stderr(err_a):
                res_a = cli_mod._process_one(str(src), str(out_a), _make_args(out_a))
            self.assertEqual(calls_a, [("vulkan", False), ("vulkan", True)])
            self.assertEqual(res_a["backend"], "vulkan")
            self.assertTrue(res_a["gpu_refine"])
            self.assertIn("retrying with --gpu-refine", err_a.getvalue())

            # Case B: --no-gpu-refine fails -> --gpu-refine fails -> falls back to --backend cpu
            calls_b: list[tuple[str, bool]] = []

            def fake_enc_b(x_in, fs_in, b_in, **kw):
                calls_b.append((kw["backend_name"], kw["gpu_refine"]))
                return valid_buf, {
                    "backend": kw["backend_name"],
                    "device_name": "CPU" if kw["backend_name"] == "cpu" else "MockGPU",
                    "gpu_refine": kw["gpu_refine"],
                    "reason": "flatflac",
                    "capped_by_max_bitrate": False,
                    "probes": 1,
                    "libflac_passes": 1,
                    "frame_lengths": [len(valid_buf)],
                    "block_size": 2048,
                }

            scores_b = iter([
                {"exact": False, "snr_db": 54.10, "p01_db": 45.0, "p10_db": 49.0},
                {"exact": False, "snr_db": 54.80, "p01_db": 45.5, "p10_db": 49.5},
                {"exact": False, "snr_db": 55.05, "p01_db": 46.0, "p10_db": 50.0},
            ])
            err_b = io.StringIO()
            out_b = T / "fb_b.flac"
            with mock.patch.object(cli_mod, "encode_v11", side_effect=fake_enc_b), \
                 mock.patch.object(cli_mod, "_score_decoded", side_effect=lambda *a, **k: next(scores_b)), \
                 redirect_stderr(err_b):
                res_b = cli_mod._process_one(str(src), str(out_b), _make_args(out_b))
            self.assertEqual(calls_b, [("vulkan", False), ("vulkan", True), ("cpu", False)])
            self.assertEqual(res_b["backend"], "cpu")
            self.assertIn("retrying with --gpu-refine", err_b.getvalue())
            self.assertIn("falling back to --backend cpu", err_b.getvalue())

    def test_06_gpu_cpu_consistency_if_gpu_available(self) -> None:
        """When Vulkan or OpenCL is available, verify GPU+refine matches CPU closely and passes flac -t."""
        avail = []
        for name in ("vulkan", "opencl"):
            try:
                b = create_backend(name, device=0, duration_s=60.0, batch=True)
                if b.name == name:
                    avail.append(name)
            except Exception:
                pass
        if not avail:
            self.skipTest("No Vulkan/OpenCL GPU runtime available in this environment")

        with tempfile.TemporaryDirectory(prefix="ff-test-gpu-") as td:
            T = Path(td)
            fs = 44100
            x = _make_synthetic_pcm(fs * 3, fs, 16, channels=2, seed=77)
            src = T / "gpu_synth.flac"
            _write_pcm_flac(src, x, fs, 16)

            cpu_out = T / "cpu.flac"
            r_cpu = _run_cli([str(src), "-o", str(cpu_out), "--snr", "55", "--backend", "cpu", "--no-metadata", "--no-encoder-tag", "--json"])
            self.assertEqual(r_cpu.returncode, 0, r_cpu.stderr.decode("utf-8", "replace"))
            j_cpu = json.loads(r_cpu.stdout.decode())
            _verify_flac_t(cpu_out)

            for bname in avail:
                g_out = T / f"{bname}.flac"
                r_g = _run_cli([str(src), "-o", str(g_out), "--snr", "55", "--backend", bname, "--no-metadata", "--no-encoder-tag", "--json"])
                self.assertEqual(r_g.returncode, 0, r_g.stderr.decode("utf-8", "replace"))
                j_g = json.loads(r_g.stdout.decode())
                _verify_flac_t(g_out)
                self.assertEqual(j_g["backend"], bname)
                self.assertTrue(j_g["gpu_refine"])
                self.assertGreaterEqual(j_g["snr_db"], 55.0)
                delta_pct = abs(j_g["audio_kbps"] - j_cpu["audio_kbps"]) / j_cpu["audio_kbps"] * 100.0
                self.assertLess(delta_pct, 0.5, f"{bname} diverged from CPU: {j_g['audio_kbps']} vs {j_cpu['audio_kbps']}")


if __name__ == "__main__":
    unittest.main()
