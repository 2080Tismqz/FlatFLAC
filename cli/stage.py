"""Stage portable copies of FlatFLAC v1.1 modules (CPU + Vulkan/OpenCL GPU + metadata)."""
import sys, shutil
from pathlib import Path

files = [
    "src/" + x
    for x in (
        "flac_pack flat_lattice native_bridge lattice_policy packet_cache rate_search "
        "flac_meter flac_meta v11_engine s20 gpu_vulkan gpu_opencl"
    ).split()
] + ["scripts/encode_core", "scripts/encode_track"]


def stage(dest: Path, linux: bool):
    for name in files:
        path = Path(name + ".py")
        out = dest / path
        out.parent.mkdir(exist_ok=True, parents=True)
        (out.parent / "__init__.py").touch()
        s = path.read_text(encoding="utf-8-sig")
        if name == "src/flat_lattice":
            s = s.split("def compute_metrics")[0].replace("from scipy.fft import rfft", "")
        if name == "scripts/encode_track":
            s = s.split("def encode_track(")[0]
        if linux:
            s = s.replace('Path(__file__).resolve().parents[1] / "bin/libFLAC.dll"', "'libFLAC.so.12'")
            s = (
                s.replace("flatflac_kernel.dll", "flatflac_kernel.so")
                .replace("flatflac_rust.dll", "flatflac_rust.so")
                .replace("fn=lib.flatflac_rust", "fn=lib.render_rust")
            )
        out.write_text(s, encoding="utf8")

    # Copy GPU compute kernels (precompiled SPIR-V + OpenCL source)
    kdst = dest / "src" / "kernels"
    kdst.mkdir(parents=True, exist_ok=True)
    for kname in ("flatflac_rd.spv", "flatflac_rd.cl"):
        kp = Path("src/kernels") / kname
        if kp.exists():
            shutil.copy2(kp, kdst / kname)

    for name in ["flatflac.py", "README.md", "CHANGELOG.md", "LICENSE"]:
        shutil.copyfile("cli/" + name, dest / name)


if __name__ == "__main__":
    stage(Path(sys.argv[1]), "--linux" in sys.argv)
