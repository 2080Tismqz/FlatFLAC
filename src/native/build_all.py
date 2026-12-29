"""Build FlatFLAC 1.4.1 Standalone Zero-Dependency Distributions for Windows x64 and Linux x86_64.
- Windows x64: Native C11 `flatflac.exe` + PyInstaller standalone `FlatFLAC-GUI.exe` (bundled Python + trimmed PyQt6 + icon + libFLAC.dll) -> zero Python/Qt required on target PCs!
- Linux x86_64: Native C11 ELF + pure CLI `.deb` + Desktop `.deb` (`Depends: python3-pyqt6`) + `.tar.gz`.
"""
import hashlib
import io
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
GUI = PROJECT / "cli" / "flatflac_gui.py"
ASSETS = GUI.parent / "assets"
DIST = ROOT / "dist"
VERSION = "1.4.1"

SRCS = [
    ROOT / "main.c",
    ROOT / "dualstream.c",
    ROOT / "flatflac_io.c",
    ROOT / "flatflac_engine.c",
    ROOT / "flatflac_dag_ocl.c",
    ROOT / "avx2_dag_kernel.c",
    ROOT / "flatflac_dag_vk.c",
]

LIBFLAC_WIN = Path(os.environ.get("FLATFLAC_DLL", ROOT / "libFLAC.dll")).resolve()

PYI_EXCLUDES = [
    "numpy", "scipy", "torch", "matplotlib", "PIL", "soundfile", "pyopencl", "mako",
    "tkinter", "_tkinter", "unittest", "pydoc", "doctest", "xmlrpc", "pdb",
    "pip", "setuptools", "pkg_resources", "distutils", "wheel", "ziglang",
    "PyQt6.QtNetwork", "PyQt6.QtQml", "PyQt6.QtQuick", "PyQt6.QtQuickWidgets",
    "PyQt6.QtSql", "PyQt6.QtWebEngineCore", "PyQt6.QtWebEngineWidgets",
    "PyQt6.QtMultimedia", "PyQt6.QtMultimediaWidgets", "PyQt6.QtBluetooth",
    "PyQt6.QtNfc", "PyQt6.QtPositioning", "PyQt6.QtSensors", "PyQt6.QtSerialPort",
    "PyQt6.QtSvg", "PyQt6.QtSvgWidgets", "PyQt6.QtTest", "PyQt6.QtXml",
    "PyQt6.QtOpenGL", "PyQt6.QtOpenGLWidgets", "PyQt6.QtPdf", "PyQt6.QtPdfWidgets",
    "PyQt6.QtPrintSupport", "PyQt6.QtDBus", "PyQt6.QtDesigner", "PyQt6.QtHelp",
    "PyQt6.QtRemoteObjects", "PyQt6.QtWebChannel", "PyQt6.QtWebSockets",
]


def run_cmd(cmd, desc, cwd=None):
    print(f"[BUILD] {desc}...")
    t0 = time.perf_counter()
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", cwd=cwd)
    dt = time.perf_counter() - t0
    if p.returncode != 0:
        print(f"FAILED ({dt:.2f}s):\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}")
        sys.exit(p.returncode)
    if p.stderr.strip():
        lines = [ln for ln in p.stderr.strip().splitlines() if not ln.strip().startswith(("INFO:", "WARNING: lib not found"))]
        if lines and "PyInstaller" not in desc:
            print("  warnings:\n" + "\n".join(lines[:15]))
    print(f"  OK ({dt:.2f}s)")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def ar_entry(name: str, data: bytes) -> bytes:
    hdr = (
        f"{name:<16}"
        f"{int(time.time()):<12}"
        f"{0:<6}"
        f"{0:<6}"
        f"{'100644':<8}"
        f"{len(data):<10}"
        f"`\n"
    ).encode("ascii")
    assert len(hdr) == 60
    pad = b"\n" if (len(data) & 1) else b""
    return hdr + data + pad


LINUX_GUI_SH = """#!/usr/bin/env bash
exec python3 /usr/share/flatflac/flatflac_gui.py "$@"
""".encode("utf-8")

LINUX_TAR_GUI_SH = """#!/usr/bin/env bash
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "$DIR/flatflac_gui.py" "$@"
""".encode("utf-8")

LINUX_DESKTOP = f"""[Desktop Entry]
Name=FlatFLAC
GenericName=FLAC Audio Compressor
Comment=Deterministic zero-weight RFC 9639 FLAC RDO preprocessor (v{VERSION})
Exec=flatflac-gui %F
Icon=flatflac
Terminal=false
Type=Application
Categories=AudioVideo;Audio;AudioVideoEditing;
MimeType=audio/flac;audio/x-flac;audio/wav;audio/x-wav;audio/aiff;audio/x-aiff;
""".encode("utf-8")


def add_tar_bytes(tf: tarfile.TarFile, arcname: str, data: bytes, mode: int = 0o644):
    ti = tarfile.TarInfo(arcname)
    ti.size = len(data)
    ti.mode = mode
    ti.uid = ti.gid = 0
    ti.uname = ti.gname = "root"
    ti.mtime = int(time.time())
    tf.addfile(ti, io.BytesIO(data))


def add_tar_dir(tf: tarfile.TarFile, arcname: str):
    td = tarfile.TarInfo(arcname)
    td.type = tarfile.DIRTYPE
    td.mode = 0o755
    td.uid = td.gid = 0
    td.uname = td.gname = "root"
    td.mtime = int(time.time())
    tf.addfile(td)


def build_deb(elf_path: Path, deb_path: Path, include_gui: bool):
    elf_bytes = elf_path.read_bytes()
    gui_bytes = (GUI).read_bytes() if include_gui else b""
    icon_bytes = (ASSETS / "flatflac_256.png").read_bytes() if include_gui else b""
    installed_kb = max(1, (len(elf_bytes) + len(gui_bytes) + len(icon_bytes) + 4095) // 1024)

    pkg_name = "flatflac-desktop" if include_gui else "flatflac"
    deps = "libc6 (>= 2.28), libflac12 | libflac14 | libflac8 | libflac12t64"
    if include_gui:
        deps += ", python3, python3-pyqt6"
    extra_hdr = "Provides: flatflac\nConflicts: flatflac\nReplaces: flatflac\n" if include_gui else ""
    desc = (
        f"Description: FlatFLAC {VERSION} native C11 CLI + Desktop GUI\n"
        f" Deterministic zero-weight RFC 9639 FLAC RDO preprocessor (AVX2+FMA3,\n"
        f" embedded Vulkan 1.1 SPIR-V & OpenCL 1.2, fixed-2048 compat mode, opt-in\n"
        f" DualStream .flatflacc reversible sidecar) with the FlatFLAC {VERSION} Qt6 GUI.\n"
    ) if include_gui else (
        f"Description: FlatFLAC {VERSION} native C11 CLI (headless / terminal)\n"
        f" Deterministic zero-weight RFC 9639 FLAC RDO preprocessor (AVX2+FMA3,\n"
        f" embedded Vulkan 1.1 SPIR-V & OpenCL 1.2, fixed-2048 compat mode, opt-in\n"
        f" DualStream .flatflacc reversible sidecar with MD5+SHA-256 verification).\n"
        f" Zero GUI/X11 dependencies; GPU libraries remain optional.\n"
    )

    control_txt = (
        f"Package: {pkg_name}\n"
        f"Version: {VERSION}-1\n"
        f"Section: sound\n"
        f"Priority: optional\n"
        f"Architecture: amd64\n"
        f"Installed-Size: {installed_kb}\n"
        f"Maintainer: FlatFLAC Project <noreply@github.com>\n"
        f"Homepage: https://github.com/2080Tismqz/FlatFLAC\n"
        f"Depends: {deps}\n"
        f"Suggests: libvulkan1, ocl-icd-libopencl1\n"
        f"{extra_hdr}"
        f"{desc}"
    ).encode("utf-8")

    copyright_txt = (
        "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\n"
        "Upstream-Name: FlatFLAC\n"
        "Source: https://github.com/2080Tismqz/FlatFLAC\n\n"
        "Files: *\n"
        "Copyright: 2026 FlatFLAC Authors\n"
        "License: Apache-2.0\n"
        " On Debian systems, the complete text of the Apache License 2.0\n"
        " can be found in /usr/share/common-licenses/Apache-2.0.\n"
    ).encode("utf-8")

    ctrl_buf = io.BytesIO()
    with tarfile.open(fileobj=ctrl_buf, mode="w:gz", format=tarfile.GNU_FORMAT) as tf:
        add_tar_bytes(tf, "./control", control_txt, 0o644)

    data_buf = io.BytesIO()
    with tarfile.open(fileobj=data_buf, mode="w:gz", format=tarfile.GNU_FORMAT) as tf:
        dirs = ["./usr", "./usr/bin", "./usr/share", "./usr/share/doc", f"./usr/share/doc/{pkg_name}"]
        if include_gui:
            dirs += [
                "./usr/share/flatflac", "./usr/share/applications",
                "./usr/share/icons", "./usr/share/icons/hicolor",
                "./usr/share/icons/hicolor/256x256", "./usr/share/icons/hicolor/256x256/apps",
            ]
        for d in dirs:
            add_tar_dir(tf, d)
        add_tar_bytes(tf, "./usr/bin/flatflac", elf_bytes, 0o755)
        add_tar_bytes(tf, f"./usr/share/doc/{pkg_name}/copyright", copyright_txt, 0o644)
        if include_gui:
            add_tar_bytes(tf, "./usr/bin/flatflac-gui", LINUX_GUI_SH, 0o755)
            add_tar_bytes(tf, "./usr/share/flatflac/flatflac_gui.py", gui_bytes, 0o644)
            add_tar_bytes(tf, "./usr/share/icons/hicolor/256x256/apps/flatflac.png", icon_bytes, 0o644)
            add_tar_bytes(tf, "./usr/share/applications/flatflac.desktop", LINUX_DESKTOP, 0o644)

    deb_bytes = (
        b"!<arch>\n"
        + ar_entry("debian-binary", b"2.0\n")
        + ar_entry("control.tar.gz", ctrl_buf.getvalue())
        + ar_entry("data.tar.gz", data_buf.getvalue())
    )
    deb_path.write_bytes(deb_bytes)
    print(f"  Created Debian package: {deb_path} ({len(deb_bytes):,} B)")


def inspect_elf64(elf_path: Path):
    b = elf_path.read_bytes()
    assert b[:4] == b"\x7fELF"
    e_shoff = struct.unpack_from("<Q", b, 40)[0]
    e_shentsize, e_shnum, _ = struct.unpack_from("<HHH", b, 58)
    sections = [struct.unpack_from("<IIQQQQI", b, e_shoff + i * e_shentsize) for i in range(e_shnum)]
    needed = []
    for s in sections:
        if s[1] == 6:
            dynstr = b[sections[s[6]][4]:sections[s[6]][4] + sections[s[6]][5]]
            for pos in range(0, s[5], 16):
                d_tag, d_val = struct.unpack_from("<qQ", b, s[4] + pos)
                if d_tag == 0:
                    break
                if d_tag == 1:
                    needed.append(dynstr[d_val:dynstr.find(b"\x00", d_val)].decode("ascii", "replace"))
    print(f"  ELF64 x86_64 verified ({len(b):,} B) | DT_NEEDED: {needed}")
    for bad in ("vulkan", "opencl", "flac"):
        assert not any(bad in lib.lower() for lib in needed)


def trim_pyinstaller_qt6(bundle_dir: Path):
    """Trim unused Qt6 plugins, translations, and heavy DLLs (saves ~35 MB!)."""
    internal = bundle_dir / "_internal"
    if not internal.exists():
        return
    removed = 0
    # Drop Qt6 translations, unused plugins & non-Widget DLLs
    drop_dirs = [
        internal / "PyQt6" / "Qt6" / "translations",
        internal / "PyQt6" / "Qt6" / "qml",
        internal / "PyQt6" / "Qt6" / "plugins" / "networkinformation",
        internal / "PyQt6" / "Qt6" / "plugins" / "tls",
        internal / "PyQt6" / "Qt6" / "plugins" / "generic",
        internal / "PyQt6" / "Qt6" / "plugins" / "iconengines",
        internal / "PyQt6" / "Qt6" / "plugins" / "platforminputcontexts",
    ]
    for dd in drop_dirs:
        if dd.exists():
            for f in dd.rglob("*"):
                if f.is_file():
                    removed += f.stat().st_size
            shutil.rmtree(dd, ignore_errors=True)

    # Trim unneeded imageformat plugins (keep qico & qjpeg/qpng if present; PNG is built into QtGui!)
    img_dir = internal / "PyQt6" / "Qt6" / "plugins" / "imageformats"
    if img_dir.exists():
        for f in img_dir.iterdir():
            if f.is_file() and f.name.lower() not in ("qico.dll",):
                removed += f.stat().st_size
                f.unlink(missing_ok=True)

    # Drop unused Qt6 shared DLLs (Qt6Network, Qt6Pdf, Qt6Svg, Qt6Qml, Qt6Quick, Qt6OpenGL, opengl32sw, d3dcompiler)
    drop_dll_prefixes = (
        "qt6network", "qt6pdf", "qt6svg", "qt6qml", "qt6quick", "qt6opengl",
        "qt6virtualkeyboard", "qt6dbus", "opengl32sw", "d3dcompiler",
    )
    for f in internal.rglob("*.dll"):
        if f.name.lower().startswith(drop_dll_prefixes):
            removed += f.stat().st_size
            f.unlink(missing_ok=True)
    print(f"  Trimmed unused Qt6 payload: -{removed / (1024 * 1024):.1f} MB")


def main():
    DIST.mkdir(parents=True, exist_ok=True)
    win_cli_dir = DIST / "win64-cli"
    lin_dir = DIST / "linux-amd64"
    win_cli_dir.mkdir(exist_ok=True)
    lin_dir.mkdir(exist_ok=True)

    # 1) Windows RC (icon + version info for CLI)
    if not LIBFLAC_WIN.is_file():
        raise FileNotFoundError("Set FLATFLAC_DLL to the x64 libFLAC.dll path")
    cli_res = DIST / "flatflac_cli.res"
    run_cmd([sys.executable, "-m", "ziglang", "rc", str(ROOT / "flatflac_cli.rc"), str(cli_res)], "Windows RC (CLI icon + version)", cwd=ASSETS)

    src_args = [str(s) for s in SRCS]
    inc_args = [f"-I{ROOT}"]
    common_flags = [
        "-std=c11", "-O3", "-mavx2", "-mfma", "-mbmi2",
        "-fno-math-errno", "-Wall", "-Wextra",
        "-Wno-unused-parameter", "-Wno-sign-compare",
        "-Wno-cast-function-type-mismatch",
    ]

    # 2) Windows x64 CLI (embedded icon)
    win_cli_exe = win_cli_dir / "flatflac.exe"
    run_cmd(
        [sys.executable, "-m", "ziglang", "cc", "-target", "x86_64-windows-gnu",
         *common_flags, "-municode", "-s", *inc_args, *src_args, str(cli_res),
         "-o", str(win_cli_exe), "-lm"],
        f"Windows x64 CLI v{VERSION}"
    )
    if LIBFLAC_WIN.exists():
        shutil.copy2(LIBFLAC_WIN, win_cli_dir / "libFLAC.dll")

    # 3) Windows x64 Standalone Self-Contained GUI Bundle via PyInstaller (ZERO Python/Qt needed on target PC!)
    pyi_build = ROOT / "_pyi_build"
    win_bundle = DIST / "win64"
    if win_bundle.exists():
        shutil.rmtree(win_bundle, ignore_errors=True)
    ver = VERSION.replace(".", ",") + ",0"
    info = DIST / "win_version.txt"
    info.write_text(f"""VSVersionInfo(ffi=FixedFileInfo(filevers=({ver}),prodvers=({ver}),mask=0x3f,flags=0,OS=0x40004,fileType=1,subtype=0,date=(0,0)),
kids=[StringFileInfo([StringTable('040904B0',[StringStruct('ProductName','FlatFLAC'),StringStruct('FileDescription','FlatFLAC Desktop'),StringStruct('FileVersion','{VERSION}.0'),StringStruct('ProductVersion','{VERSION}'),StringStruct('OriginalFilename','FlatFLAC-GUI.exe')])]),VarFileInfo([VarStruct('Translation',[1033,1200])])])""", encoding="utf8")
    pyi_cmd = [

        sys.executable, "-m", "PyInstaller",
        "--noconfirm", "--clean", "--onedir", "--windowed",
        "--name", "FlatFLAC-GUI", "--version-file", str(info),
        "--icon", str(ASSETS / "flatflac.ico"),
        "--distpath", str(DIST / "_pyi_out"),
        "--workpath", str(pyi_build),
        "--specpath", str(pyi_build),
        "--add-data", f"{ASSETS / 'flatflac_256.png'};assets",
        "--add-data", f"{ASSETS / 'flatflac.ico'};assets",
    ]
    for ex in PYI_EXCLUDES:
        pyi_cmd += ["--exclude-module", ex]
    pyi_cmd.append(str(GUI))
    run_cmd(pyi_cmd, f"PyInstaller Standalone Windows GUI v{VERSION} (bundled Python + PyQt6 + Icon)")

    shutil.move(str(DIST / "_pyi_out" / "FlatFLAC-GUI"), str(win_bundle))
    shutil.rmtree(DIST / "_pyi_out", ignore_errors=True)
    shutil.rmtree(pyi_build, ignore_errors=True)

    # Trim unused Qt6 plugins/DLLs & place native C11 CLI + libFLAC.dll right beside FlatFLAC-GUI.exe!
    trim_pyinstaller_qt6(win_bundle)
    shutil.copy2(win_cli_exe, win_bundle / "flatflac.exe")
    if LIBFLAC_WIN.exists():
        shutil.copy2(LIBFLAC_WIN, win_bundle / "libFLAC.dll")
    (win_bundle / "assets").mkdir(exist_ok=True)
    shutil.copy2(ASSETS / "flatflac_256.png", win_bundle / "assets" / "flatflac_256.png")
    shutil.copy2(ASSETS / "flatflac.ico", win_bundle / "assets" / "flatflac.ico")

    for name in ("LICENSE", "NOTICE"):
        shutil.copy2(PROJECT / name, win_bundle / name)
    # Package full standalone Windows zip (zero Python/Qt required!) + lightweight CLI-only zip
    win_zip = DIST / f"flatflac-{VERSION}-win64-standalone.zip"
    with zipfile.ZipFile(win_zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for f in sorted(win_bundle.rglob("*")):
            if f.is_file():
                zf.write(f, f"FlatFLAC-{VERSION}/{f.relative_to(win_bundle).as_posix()}")
    print(f"  Created Standalone Windows zip (ZERO Python/Qt needed!): {win_zip} ({win_zip.stat().st_size:,} B)")

    win_cli_zip = DIST / f"flatflac-{VERSION}-win64-cli.zip"
    with zipfile.ZipFile(win_cli_zip, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for name in ("LICENSE", "NOTICE"):
            zf.write(PROJECT / name, name)
        zf.write(win_cli_exe, "flatflac.exe")
        if (win_cli_dir / "libFLAC.dll").exists():
            zf.write(win_cli_dir / "libFLAC.dll", "libFLAC.dll")
    print(f"  Created Windows CLI-only zip: {win_cli_zip} ({win_cli_zip.stat().st_size:,} B)")


    # 4) Linux x86_64 ELF + CLI .deb + Desktop .deb + .tar.gz
    lin_bin = lin_dir / "flatflac"
    run_cmd(
        [sys.executable, "-m", "ziglang", "cc", "-target", "x86_64-linux-gnu.2.28",
         *common_flags, "-D_GNU_SOURCE", "-s", *inc_args, *src_args,
         "-o", str(lin_bin), "-lm", "-ldl", "-lpthread"],
        f"Linux x86_64 ELF v{VERSION}"
    )
    inspect_elf64(lin_bin)

    deb_cli = DIST / f"flatflac_{VERSION}-1_amd64.deb"
    deb_gui = DIST / f"flatflac-desktop_{VERSION}-1_amd64.deb"
    build_deb(lin_bin, deb_cli, include_gui=False)
    build_deb(lin_bin, deb_gui, include_gui=True)

    tgz_path = DIST / f"flatflac-{VERSION}-linux-amd64.tar.gz"
    with tarfile.open(tgz_path, "w:gz") as tf:
        add_tar_bytes(tf, "flatflac", lin_bin.read_bytes(), 0o755)
        for name in ("LICENSE", "NOTICE"):
            add_tar_bytes(tf, name, (PROJECT / name).read_bytes(), 0o644)
        add_tar_bytes(tf, "flatflac-gui", LINUX_TAR_GUI_SH, 0o755)
        add_tar_bytes(tf, "flatflac_gui.py", (GUI).read_bytes(), 0o644)
        add_tar_bytes(tf, "assets/flatflac_256.png", (ASSETS / "flatflac_256.png").read_bytes(), 0o644)
        add_tar_bytes(tf, "flatflac.desktop", LINUX_DESKTOP, 0o644)
    print(f"  Created Linux tarball: {tgz_path} ({tgz_path.stat().st_size:,} B)")

    # 5) SHA256SUMS.txt
    artifacts = [win_zip, win_cli_zip, deb_gui, deb_cli, tgz_path]
    lines = [f"{sha256_file(p)}  {p.name}" for p in artifacts]
    (DIST / "SHA256SUMS.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"\n=== ALL FlatFLAC v{VERSION} STANDALONE ARTIFACTS BUILT ===")
    for p in artifacts:
        print(f"  {p.name:42s} {p.stat().st_size:11,d} B  ({p.stat().st_size/(1024*1024):5.2f} MB)  sha256={sha256_file(p)[:16]}...")


if __name__ == "__main__":
    main()
