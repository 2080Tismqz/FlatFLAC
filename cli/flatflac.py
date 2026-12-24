"""FlatFLAC v1.2.0 CLI — deterministic CPU & Vulkan/OpenCL GPU hybrid RDO preprocessor for standard FLAC."""
from __future__ import annotations

import argparse
import io
import json
import math
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Optional

import numpy as np
import soundfile as sf

from src.flac_meta import (
    build_seektable,
    detect_recompression,
    inject_metadata,
    parse_flac_metadata_blocks,
    read_flac_metadata_file,
)
from src.flac_pack import SUPPORTED_RATES
from src.v11_engine import BudgetError, encode_v11

VERSION = "1.2.0"
PRESETS = {"compact": 45.0, "balanced": 55.0, "quality": 65.0}
SUPPORTED_EXTS = {".flac", ".wav", ".wave", ".aif", ".aiff", ".aifc"}
STDIN_RAM_LIMIT = 256 * 1024 * 1024  # 256 MB before spilling stdin to temporary file

_ACTIVE_TMPS: set[Path] = set()
_TMP_LOCK = threading.Lock()
_ABORTED = False


def _win_long(p: Path) -> str:
    """Use Windows \\?\\ extended-length path prefix when needed for CJK/long paths."""
    s = str(p.resolve()) if not p.is_absolute() else str(p)
    if os.name == "nt" and len(s) >= 240 and not s.startswith("\\\\?\\"):
        return ("\\\\?\\UNC\\" + s[2:]) if s.startswith("\\\\") else ("\\\\?\\" + s)
    return s


def _register_tmp(p: Path):
    with _TMP_LOCK:
        _ACTIVE_TMPS.add(p)


def _unregister_tmp(p: Path):
    with _TMP_LOCK:
        _ACTIVE_TMPS.discard(p)


def _cleanup_all_tmps():
    with _TMP_LOCK:
        for p in list(_ACTIVE_TMPS):
            try:
                p.unlink(missing_ok=True)
            except Exception:
                pass
        _ACTIVE_TMPS.clear()


def _signal_handler(signum, frame):
    global _ABORTED
    _ABORTED = True
    _cleanup_all_tmps()
    sys.stderr.write(f"\nflatflac: interrupted by signal {signum}, cleaned temporary files.\n")
    sys.exit(4)


def _find_flac_verifier() -> str:
    if os.name == "nt":
        for cand in (
            Path(__file__).resolve().parent / "bin" / "flac.exe",
            Path(__file__).resolve().parents[1] / "bin" / "flac.exe",
        ):
            if cand.exists():
                return str(cand)
        return "flac.exe"
    return "/usr/bin/flac" if Path("/usr/bin/flac").exists() else "flac"


def _ffmpeg_pipe_hint(src_label: str, args) -> str:
    mode_flag = (
        f"--auto {args.auto}" if args.auto
        else f"--snr {args.snr:g}" if args.snr is not None
        else f"--bitrate {args.bitrate:g}"
    )
    out_hint = str(args.output) if args.output else "out.flac"
    return (
        f'Hint — convert via FFmpeg pipe:\n'
        f'  ffmpeg -i "{src_label}" -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - {mode_flag} -o "{out_hint}"'
    )


def _score_decoded(x: np.ndarray, buf: bytes, fs: int, b: int) -> dict:
    power = error = 0.0
    blocks = []
    with sf.SoundFile(io.BytesIO(buf)) as f:
        if (f.samplerate, f.channels, f.frames, f.subtype) != (fs, x.shape[1], len(x), f"PCM_{b}"):
            raise RuntimeError("Decoded stream geometry changed")
        for pos in range(0, len(x), 262144):
            a = x[pos:pos + 262144].astype("d")
            y = f.read(len(a), dtype="int32", always_2d=True)
            if y.shape != a.shape:
                raise RuntimeError("Truncated FLAC decode")
            d = a - (y >> (32 - b))
            p = (a * a).sum(axis=1)
            e = (d * d).sum(axis=1)
            power += float(p.sum())
            error += float(e.sum())
            n = len(a) // 512 * 512
            if n:
                pb = p[:n].reshape(-1, 512).sum(1)
                eb = e[:n].reshape(-1, 512).sum(1)
                scale = 2.0 ** (2 * b - 2)
                active = pb > 1024e-6 * scale
                if np.any(active):
                    blocks.append(10.0 * np.log10((pb[active] + 1e-18 * scale) / (eb[active] + 1e-18 * scale)))
    if not power and error:
        raise RuntimeError("Silence was altered")
    values = np.concatenate(blocks) if blocks else np.array([])
    p01 = p10 = None
    if error and len(values):
        p01 = float(np.percentile(values, 1))
        p10 = float(np.percentile(np.clip(values, -20, 140), 10))
    return dict(
        exact=(error == 0.0),
        snr_db=(10.0 * math.log10(power / error) if error else None),
        p01_db=p01,
        p10_db=p10,
    )


def _read_audio_source(src_spec: str, args) -> tuple[np.ndarray, int, int, list[tuple[int, bytes]], int, Optional[bytes]]:
    """Read PCM16/24 mono/stereo WAV/FLAC/AIFF from file or stdin ('-').

    Returns (pcm_int32, fs, bits, source_flac_blocks, orig_bytes, raw_stdin_bytes_if_flac).
    """
    is_stdin = (src_spec == "-")
    raw_bytes: Optional[bytes] = None
    spill_path: Optional[Path] = None
    source_blocks: list[tuple[int, bytes]] = []
    orig_bytes = 0

    try:
        if is_stdin:
            # Buffer stdin in RAM up to 256 MB, spill to temp file if larger
            chunks = []
            total = 0
            while True:
                blk = sys.stdin.buffer.read(1024 * 1024)
                if not blk:
                    break
                total += len(blk)
                if spill_path is None and total > STDIN_RAM_LIMIT:
                    tf = tempfile.NamedTemporaryFile(prefix="flatflac-stdin-", delete=False)
                    spill_path = Path(tf.name)
                    _register_tmp(spill_path)
                    for c in chunks:
                        tf.write(c)
                    chunks.clear()
                    tf.write(blk)
                    tf.close()
                elif spill_path is not None:
                    with spill_path.open("ab") as f:
                        f.write(blk)
                else:
                    chunks.append(blk)
            orig_bytes = total
            if orig_bytes == 0:
                raise ValueError("Empty stdin stream")
            if spill_path is None:
                raw_bytes = b"".join(chunks)
                if raw_bytes[:4] == b"fLaC":
                    source_blocks, _ = parse_flac_metadata_blocks(raw_bytes)
                sf_target = io.BytesIO(raw_bytes)
            else:
                source_blocks = read_flac_metadata_file(spill_path)
                sf_target = _win_long(spill_path)
        else:
            p = Path(src_spec)
            if not p.is_file():
                raise ValueError(f"Input file not found: {p}")
            orig_bytes = p.stat().st_size
            sf_target = _win_long(p)
            if p.suffix.lower() == ".flac":
                source_blocks = read_flac_metadata_file(p)

        try:
            info = sf.info(sf_target)
        except Exception as exc:
            raise ValueError(f"Unsupported or unreadable audio input ({exc}).\n{_ffmpeg_pipe_hint(src_spec, args)}")

        if (
            info.format not in ("WAV", "WAVEX", "FLAC", "AIFF")
            or info.subtype not in ("PCM_16", "PCM_24")
            or info.channels not in (1, 2)
            or info.samplerate not in SUPPORTED_RATES
            or not (0 < info.frames < 2**30)
        ):
            raise ValueError(
                f"Unsupported format: {info.format} {info.subtype} {info.channels}ch {info.samplerate} Hz "
                f"(expected 16/24-bit mono/stereo WAV/FLAC/AIFF at 44.1/48/96 kHz).\n{_ffmpeg_pipe_hint(src_spec, args)}"
            )

        b = 16 if info.subtype == "PCM_16" else 24
        if isinstance(sf_target, io.BytesIO):
            sf_target.seek(0)
        raw_pcm, fs = sf.read(sf_target, dtype="int32", always_2d=True)
        if len(raw_pcm) != info.frames:
            raise RuntimeError("Truncated audio input")
        x = np.ascontiguousarray(raw_pcm >> (32 - b), dtype=np.int32)
        return x, fs, b, source_blocks, orig_bytes, (raw_bytes if (is_stdin and source_blocks) else None)
    finally:
        if spill_path is not None:
            _unregister_tmp(spill_path)
            spill_path.unlink(missing_ok=True)


def _free_name(path: Path, reserved=None) -> Path:
    """Preserve the stem and choose the lowest available suffix."""
    candidate = path
    index = 0
    while os.path.lexists(_win_long(candidate)) or (
        reserved is not None and os.path.normcase(str(candidate)) in reserved
    ):
        index += 1
        candidate = path.with_name(f"{path.stem} ({index}){path.suffix}")
    if reserved is not None:
        reserved.add(os.path.normcase(str(candidate)))
    return candidate


def _process_one(src_spec: str, out_spec: str, args, *, is_batch: bool = False) -> dict:
    start = time.perf_counter()
    is_stdin = (src_spec == "-")
    is_stdout = (out_spec == "-")
    src_path = None if is_stdin else Path(src_spec)
    out_path = None if is_stdout else Path(out_spec)

    if not is_stdout:
        assert out_path is not None
        if out_path.suffix.lower() != ".flac":
            raise ValueError(f"Output path must end with .flac: {out_path}")
        original_out = out_path
        if getattr(args, "auto_rename", False):
            out_path = _free_name(original_out)
            out_spec = str(out_path)
        same_file = (src_path is not None and out_path.exists() and src_path.resolve() == out_path.resolve())
        if same_file and not args.in_place:
            raise ValueError("Input and output are the same path; pass --in-place explicitly for atomic replacement")
        if out_path.exists() and not same_file:
            if args.skip_existing:
                return dict(
                    version=VERSION, status="skipped_existing", source=src_spec, output=out_spec,
                    seconds=time.perf_counter() - start,
                )
            if not args.force:
                raise ValueError(f"Output already exists: {out_path} (use --force or --skip-existing)")
        if not args.dry_run and not out_path.parent.is_dir():
            out_path.parent.mkdir(parents=True, exist_ok=True)

    goal = PRESETS.get(args.auto, args.snr)
    mode_name = "auto" if args.auto else ("snr" if goal is not None else "bitrate")
    mode_desc = (
        f"--auto {args.auto}" if args.auto
        else (f"--snr {goal:g}" if goal is not None else f"--bitrate {args.bitrate:g}")
    )
    if args.max_bitrate is not None:
        mode_desc += f" --max-bitrate {args.max_bitrate:g}"

    x, fs, b, source_blocks, orig_bytes, stdin_flac_bytes = _read_audio_source(src_spec, args)

    # Anti-recompression guard
    recomp_warn = detect_recompression(source_blocks, x, b)
    if recomp_warn and not args.force:
        raise ValueError(f"Recompression guard triggered: {recomp_warn}. Pass --force to override.")

    if args.dry_run:
        dt = time.perf_counter() - start
        return dict(
            version=VERSION, status="dry_run", source=src_spec, output=out_spec,
            mode=mode_name, bits=b, sample_rate=fs, channels=int(x.shape[1]), frames=len(x),
            orig_bytes=orig_bytes, recompression_warning=recomp_warn, seconds=dt,
        )

    copy_meta = not args.no_metadata
    enc_tag = None if args.no_encoder_tag else f"FlatFLAC {VERSION} ({mode_desc})"
    # Account for small non-picture metadata overhead (SEEKTABLE + VORBIS_COMMENT) in bitrate/max-bitrate budgets
    small_meta_bytes = 0
    if (copy_meta or enc_tag) and not any(bt == 6 for bt, _ in source_blocks):  # 6 == BLOCK_PICTURE
        est_seek = (max(1, int(len(x) / fs)) + 1) * 18 + 4 if copy_meta else 0
        est_vc = sum(len(p) + 4 for bt, p in source_blocks if bt != 0) + (len(enc_tag or "") + 64)
        if est_seek + est_vc < 4096:
            small_meta_bytes = est_seek + est_vc
    eff_bitrate = max(1.0, args.bitrate - small_meta_bytes * fs / 125.0 / len(x)) if args.bitrate is not None else None
    eff_max_br = max(1.0, args.max_bitrate - small_meta_bytes * fs / 125.0 / len(x)) if args.max_bitrate is not None else None

    trace = [] if args.trace else None

    def _run_and_verify(req_backend: str, req_refine: bool):
        raw_buf, eng_info = encode_v11(
            x, fs, b,
            bitrate=eff_bitrate,
            snr=goal,
            max_bitrate=eff_max_br,
            workers=args.workers,
            backend_name=req_backend,
            device=args.device,
            batch=is_batch,
            gpu_refine=req_refine,
            gap_retry=getattr(args, "gap_retry", True),
            trace=trace,
        )
        raw_audio_bytes = len(raw_buf)
        out_buf = raw_buf
        # Splice preserved metadata + ENCODER tag + rebuilt valid SEEKTABLE
        seek_payload = build_seektable(eng_info["frame_lengths"], eng_info["block_size"], len(x), fs) if copy_meta else None
        if copy_meta or enc_tag:
            out_buf = inject_metadata(
                out_buf, source_blocks,
                copy_metadata=copy_meta,
                encoder_tag=enc_tag,
                seektable_payload=seek_payload,
            )
        # --keep-smaller: if source is already FLAC and new output is not smaller, copy original FLAC losslessly
        kept = False
        if args.keep_smaller and source_blocks and len(out_buf) >= orig_bytes:
            kept = True
            if stdin_flac_bytes is not None:
                out_buf = stdin_flac_bytes
            elif src_path is not None:
                out_buf = src_path.read_bytes()
        dec_stats = _score_decoded(x, out_buf, fs, b)
        return out_buf, raw_audio_bytes, eng_info, kept, dec_stats

    def _snr_failed(eng_info: dict, kept: bool, dec_stats: dict) -> bool:
        return bool(
            goal is not None
            and not kept
            and not eng_info.get("capped_by_max_bitrate")
            and not dec_stats["exact"]
            and dec_stats["snr_db"] < goal - 1e-4
        )

    buf, audio_bytes, eng, kept_original, stats = _run_and_verify(args.backend, args.gpu_refine)

    # Automatic fallback when --no-gpu-refine fails post-decode float64 SNR verification:
    # 1) Retry same GPU backend with --gpu-refine enabled
    # 2) If still below goal, fall back to deterministic --backend cpu
    if _snr_failed(eng, kept_original, stats):
        if eng.get("backend") in ("vulkan", "opencl") and not eng.get("gpu_refine", False):
            gpu_backend = eng["backend"]
            print(
                f"flatflac: warning: {gpu_backend} --no-gpu-refine post-decode SNR "
                f"{stats['snr_db']:.4f} dB < {goal:g} dB; retrying with --gpu-refine",
                file=sys.stderr,
            )
            buf, audio_bytes, eng, kept_original, stats = _run_and_verify(gpu_backend, True)
            if _snr_failed(eng, kept_original, stats):
                print(
                    f"flatflac: warning: {gpu_backend} --gpu-refine post-decode SNR "
                    f"{stats['snr_db']:.4f} dB < {goal:g} dB; falling back to --backend cpu",
                    file=sys.stderr,
                )
                buf, audio_bytes, eng, kept_original, stats = _run_and_verify("cpu", False)

    if _snr_failed(eng, kept_original, stats):
        raise RuntimeError(f"SNR verification failed: got {stats['snr_db']:.4f} dB < {goal} dB")

    # Atomic write + optional flac -t verification
    verifier = _find_flac_verifier()
    if is_stdout:
        if args.verify:
            with tempfile.TemporaryDirectory(prefix="flatflac-ver-") as td:
                tp = Path(td) / "stream.flac"
                tp.write_bytes(buf)
                subprocess.run([verifier, "-s", "-t", str(tp)], check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        sys.stdout.buffer.write(buf)
        sys.stdout.buffer.flush()
    else:
        assert out_path is not None
        fd, name = tempfile.mkstemp(dir=_win_long(out_path.parent), prefix=".flatflac-", suffix=".tmp")
        os.close(fd)
        tmp_path = Path(name)
        _register_tmp(tmp_path)
        try:
            with open(_win_long(tmp_path), "wb") as f:
                f.write(buf)
                f.flush()
                os.fsync(f.fileno())
            if args.verify:
                subprocess.run([verifier, "-s", "-t", _win_long(tmp_path)], check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            if same_file or args.force:
                os.replace(_win_long(tmp_path), _win_long(out_path))
            else:
                while True:
                    try:
                        if os.name == "nt":
                            os.rename(_win_long(tmp_path), _win_long(out_path))
                        else:
                            os.link(tmp_path, out_path)
                        break
                    except FileExistsError:
                        if not getattr(args, "auto_rename", False):
                            raise
                        out_path = _free_name(original_out)
                        out_spec = str(out_path)
        finally:
            _unregister_tmp(tmp_path)
            if tmp_path.exists():
                tmp_path.unlink(missing_ok=True)

    dt = time.perf_counter() - start
    reason = "kept_smaller_original" if kept_original else eng["reason"]
    result = dict(
        version=VERSION,
        status="ok",
        source=src_spec,
        output=out_spec,
        mode=mode_name,
        preset=args.auto,
        target_snr_db=goal,
        target_kbps=args.bitrate,
        max_bitrate_kbps=args.max_bitrate,
        backend=eng["backend"],
        device=eng["device_name"],
        gpu_refine=bool(eng.get("gpu_refine", False)),
        gap_retry_enabled=bool(args.bitrate is not None and getattr(args, "gap_retry", True)),
        bytes=len(buf),
        audio_bytes=audio_bytes,
        orig_bytes=orig_bytes,
        kbps=round(len(buf) * fs / 125.0 / len(x), 3),
        audio_kbps=round(audio_bytes * fs / 125.0 / len(x), 3),
        bits=b,
        sample_rate=fs,
        channels=int(x.shape[1]),
        frames=len(x),
        reason=reason,
        capped_by_max_bitrate=bool(eng.get("capped_by_max_bitrate")),
        metadata_copied=bool(copy_meta and source_blocks),
        probes=eng["probes"],
        libflac_passes=eng["libflac_passes"],
        seconds=round(dt, 3),
        rt=round((len(x) / fs) / max(dt, 1e-9), 2),
        **stats,
    )
    if trace is not None:
        result["trace"] = trace
    return result


def run(args) -> dict:
    """Programmatic single-file entry point compatible with cli/qa.py SimpleNamespace callers."""
    ns = argparse.Namespace(
        source=str(args.source),
        output=str(args.output),
        bitrate=getattr(args, "bitrate", None),
        snr=getattr(args, "snr", None),
        auto=getattr(args, "auto", None),
        max_bitrate=getattr(args, "max_bitrate", None),
        workers=getattr(args, "workers", 8),
        backend=getattr(args, "backend", "auto"),
        device=getattr(args, "device", 0),
        gpu_refine=getattr(args, "gpu_refine", True),
        gap_retry=getattr(args, "gap_retry", True),
        recursive=getattr(args, "recursive", False),
        jobs=getattr(args, "jobs", 1),
        skip_existing=getattr(args, "skip_existing", False),
        keep_smaller=getattr(args, "keep_smaller", False),
        in_place=getattr(args, "in_place", False),
        verify=getattr(args, "verify", True),
        dry_run=getattr(args, "dry_run", False),
        force=getattr(args, "force", True),
        no_metadata=getattr(args, "no_metadata", True),
        no_encoder_tag=getattr(args, "no_encoder_tag", True),
        json=getattr(args, "json", True),
        trace=getattr(args, "trace", False),
        quiet=getattr(args, "quiet", True),
        no_progress=getattr(args, "no_progress", True),
    )
    return _process_one(ns.source, ns.output, ns, is_batch=False)


def _format_summary_line(r: dict) -> str:
    if r.get("status") == "skipped_existing":
        return f"flatflac {VERSION}: skipped (exists) -> {r['output']}"
    if r.get("status") == "dry_run":
        warn = f" | WARN: {r['recompression_warning']}" if r.get("recompression_warning") else ""
        return f"flatflac {VERSION} [dry-run]: {r['source']} ({r['bits']}b/{r['sample_rate']}Hz/{r['channels']}ch){warn}"
    q = "lossless (exact)" if r["exact"] else f"SNR {r['snr_db']:.3f} dB (P10 {r['p10_db']:.2f}, P01 {r['p01_db']:.2f})"
    tgt = f"{r['target_kbps']:g} kbps" if r["mode"] == "bitrate" else f"{r['target_snr_db']:g} dB" + (f" ({r['preset']})" if r.get("preset") else "")
    return (
        f"flatflac {VERSION} [{r['backend']}]: {r['kbps']:.2f} kbps (target {tgt}) | {q} | "
        f"{r['reason']} | {r['seconds']:.2f}s ({r['rt']:.2f}x RT)"
    )


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="flatflac",
        description=(
            "FlatFLAC — Deterministic CPU & Vulkan/OpenCL GPU hybrid RDO preprocessor for standard FLAC (RFC 9639).\n"
            "Note: FlatFLAC performs whole-track global RDO. When reading from stdin ('-'), the full track is buffered "
            "in RAM (spilling to a temporary file above 256 MB) before optimization."
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    p.add_argument("--version", action="version", version=f"FlatFLAC {VERSION}")
    p.add_argument("source", help="Input audio file, directory (batch mode), or '-' for stdin")
    p.add_argument("output_pos", nargs="?", default=None, help="Output .flac path or directory (positional, backward-compatible)")
    p.add_argument("-o", "--output", dest="output_opt", default=None, help="Output .flac path, directory, or '-' for stdout")

    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--bitrate", type=float, help="Whole-file average bitrate ceiling in decimal kbps")
    g.add_argument("--snr", type=float, help="Minimum whole-track full-band SNR in dB")
    g.add_argument("--auto", choices=list(PRESETS), help="Calibrated SNR preset: compact (45 dB), balanced (55 dB), quality (65 dB)")

    p.add_argument("--max-bitrate", type=float, default=None, help="Bitrate cap (kbps) combined with --snr/--auto")
    p.add_argument("-r", "--recursive", action="store_true", help="Recurse into subdirectories in directory batch mode")
    p.add_argument("-j", "--jobs", type=int, default=1, help="Parallel file jobs in batch mode (default: 1)")
    p.add_argument("--auto-rename", action="store_true", help="Keep existing files and append (1), (2), ... on conflicts")
    p.add_argument("--skip-existing", action="store_true", help="Skip files whose output already exists")
    p.add_argument("--keep-smaller", action="store_true", help="Copy original FLAC unchanged if output is not smaller")
    p.add_argument("--in-place", action="store_true", help="Allow atomic in-place replacement of source files")

    p.add_argument("--verify", action=argparse.BooleanOptionalAction, default=True, help="Run flac -s -t post-write verification (default: on)")
    p.add_argument("--dry-run", action="store_true", help="Inspect inputs without writing outputs")
    p.add_argument("--force", action="store_true", help="Overwrite existing files and bypass recompression guard")

    p.add_argument("--no-metadata", action="store_true", help="Do not copy source FLAC metadata blocks or SEEKTABLE")
    p.add_argument("--no-encoder-tag", action="store_true", help="Do not write ENCODER / ENCODER_ORIG tags")

    portable = (Path(__file__).parent / "PORTABLE.md").is_file() and (Path(__file__).parent / "src/native_bridge.py").is_file()
    p.add_argument("--backend", choices=["auto", "cpu"] if portable else ["auto", "cpu", "vulkan", "opencl"], default="cpu" if portable else "auto", help="CPU only" if portable else "Default: auto (Vulkan with refinement, CPU fallback). OpenCL is opt-in.")
    p.add_argument("--device", type=int, default=0, help="GPU device index for vulkan/opencl backend (default: 0)")
    p.add_argument("--gap-retry", action=argparse.BooleanOptionalAction, default=True, help="Probe missing fine scales for fixed bitrate on CPU or refined GPU (default: on)")
    p.add_argument("--gpu-refine", action=argparse.BooleanOptionalAction, default=True, help="Calibrate & sparse-refine GPU boundary frames with libFLAC -8 (default: on)")
    p.add_argument("--workers", type=int, choices=range(1, 17), default=8, help="CPU libFLAC metering threads per track (1..16, default: 8)")

    p.add_argument("--json", action="store_true", help="Emit JSON (or NDJSON in batch mode) to stdout")
    p.add_argument("--trace", action="store_true", help="Include search probe trace in JSON")
    p.add_argument("-q", "--quiet", action="store_true", help="Suppress non-error stderr output")
    p.add_argument("--no-progress", action="store_true", help="Disable interactive stderr progress updates")
    return p


def main(argv: Optional[list[str]] = None) -> int:
    signal.signal(signal.SIGINT, _signal_handler)
    if hasattr(signal, "SIGTERM"):
        signal.signal(signal.SIGTERM, _signal_handler)

    parser = build_parser()
    args = parser.parse_args(argv)

    # Resolve output path (supports both positional and -o/--output)
    if args.output_pos and args.output_opt:
        parser.error("Specify output either positionally or with -o/--output, not both")
    args.output = args.output_opt or args.output_pos

    if args.auto_rename and (args.force or args.skip_existing or args.in_place or args.output == "-"):
        print("flatflac: --auto-rename requires file output and excludes --force, --skip-existing and --in-place", file=sys.stderr)
        return 2

    # Validate numeric arguments
    for name, val in (("bitrate", args.bitrate), ("snr", args.snr), ("max_bitrate", args.max_bitrate)):
        if val is not None and (not math.isfinite(val) or val <= 0 or val > 1e9):
            msg = f"Invalid --{name.replace('_', '-')}: {val}"
            if args.json:
                print(json.dumps(dict(error=msg, exit_code=2)))
            print(f"flatflac: {msg}", file=sys.stderr)
            return 2
    if args.max_bitrate is not None and args.bitrate is not None:
        msg = "--max-bitrate can only be combined with --snr or --auto"
        if args.json:
            print(json.dumps(dict(error=msg, exit_code=2)))
        print(f"flatflac: {msg}", file=sys.stderr)
        return 2
    if args.jobs < 1:
        print("flatflac: --jobs must be >= 1", file=sys.stderr)
        return 2

    src_spec = args.source
    is_dir = (src_spec != "-" and Path(src_spec).is_dir())

    # --- DIRECTORY BATCH MODE ---
    if is_dir:
        in_dir = Path(src_spec)
        if args.in_place:
            out_dir = in_dir
        else:
            if not args.output or args.output == "-":
                print("flatflac: directory mode requires -o <out_dir> (or explicit --in-place)", file=sys.stderr)
                return 2
            out_dir = Path(args.output)
            if out_dir.exists() and not out_dir.is_dir():
                print(f"flatflac: output path is not a directory: {out_dir}", file=sys.stderr)
                return 2

        pattern = "**/*" if args.recursive else "*"
        files = sorted([p for p in in_dir.glob(pattern) if p.is_file() and p.suffix.lower() in SUPPORTED_EXTS])
        dest_root = out_dir.resolve()
        if dest_root != in_dir.resolve() and dest_root.is_relative_to(in_dir.resolve()):
            files = [f for f in files if not f.resolve().is_relative_to(dest_root)]
        if not files:
            print(f"flatflac: no supported audio files found in {in_dir}", file=sys.stderr)
            return 2

        jobs = max(1, args.jobs)
        # Warm GPU context once before parallel workers if using GPU backend
        if args.backend in ("auto", "vulkan", "opencl") and not args.dry_run:
            from src.v11_engine import create_backend
            try:
                b_init = create_backend(args.backend, device=args.device, duration_s=60.0, batch=True)
                if not args.quiet:
                    print(f"flatflac {VERSION}: batch mode ({len(files)} files, jobs={jobs}, backend={b_init.name} [{b_init.device_name}])", file=sys.stderr)
            except Exception as exc:
                if args.backend != "auto":
                    print(f"flatflac: {exc}", file=sys.stderr)
                    return 2

        pairs = []
        reserved = set()
        for f in files:
            rel = f.relative_to(in_dir).with_suffix(".flac")
            dest = out_dir / rel
            if args.auto_rename:
                dest = _free_name(dest, reserved)
            pairs.append((str(f), str(dest)))

        if len({os.path.normcase(dst) for _, dst in pairs}) != len(pairs):
            print("flatflac: multiple inputs would write the same FLAC file. Rename one source first.", file=sys.stderr)
            return 2
        ok_count = 0
        fail_count = 0
        tty = sys.stderr.isatty() and not args.no_progress and not args.quiet

        def _worker(pair):
            s_p, o_p = pair
            try:
                return True, _process_one(s_p, o_p, args, is_batch=True)
            except Exception as exc:
                code = 3 if isinstance(exc, BudgetError) else 2 if isinstance(exc, ValueError) else 4
                return False, dict(status="error", source=s_p, output=o_p, error=str(exc), exit_code=code)

        with ThreadPoolExecutor(max_workers=jobs) as pool:
            futs = [pool.submit(_worker, pair) for pair in pairs]
            for idx, fut in enumerate(as_completed(futs), 1):
                ok, res = fut.result()
                if ok:
                    ok_count += 1
                else:
                    fail_count += 1
                if args.json:
                    print(json.dumps(res, ensure_ascii=False, allow_nan=False), flush=True)
                elif not args.quiet:
                    line = _format_summary_line(res) if ok else f"flatflac: ERROR [{res['source']}]: {res['error']}"
                    if tty:
                        print(f"[{idx}/{len(pairs)}] {line}", file=sys.stderr)
                    else:
                        print(f"[{idx}/{len(pairs)}] {line}", file=sys.stderr)

        if not args.quiet:
            print(f"flatflac {VERSION}: batch done — {ok_count} succeeded, {fail_count} failed.", file=sys.stderr)
        if fail_count == 0:
            return 0
        return 5 if ok_count > 0 else 3

    # --- SINGLE FILE OR PIPE MODE ---
    if not args.output:
        if args.in_place and src_spec != "-":
            args.output = src_spec
        else:
            print("flatflac: specify an output .flac path (or '-' for stdout, or --in-place)", file=sys.stderr)
            return 2
    if args.output == "-" and args.json:
        print("flatflac: cannot combine --json (stdout) with '-' audio output (stdout)", file=sys.stderr)
        return 2

    try:
        r = _process_one(src_spec, args.output, args, is_batch=False)
    except Exception as exc:
        code = 3 if isinstance(exc, BudgetError) else 2 if isinstance(exc, ValueError) else 4
        if args.json:
            print(json.dumps(dict(error=str(exc), exit_code=code), ensure_ascii=False))
        print(f"flatflac: {exc}", file=sys.stderr)
        return code

    if args.json:
        print(json.dumps(r, ensure_ascii=False, allow_nan=False))
    elif not args.quiet:
        print(_format_summary_line(r), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
