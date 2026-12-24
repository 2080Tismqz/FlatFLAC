"""Build the CPU-only Python distribution without native FlatFLAC binaries."""
import sys
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

root = Path(__file__).resolve().parents[1]
files = {name: name for name in ("FlatFLAC-GUI.pyw", "LICENSE", "NOTICE", "CHANGELOG.md",
                                 "cli/flatflac_gui.py", "cli/GUI.md")}
for mod in "flat_lattice flac_pack flac_meter flac_meta lattice_policy v11_engine s20".split():
    files[f"src/{mod}.py"] = f"src/{mod}.py"
files.update({"flatflac.py": "cli/flatflac.py", "src/native_bridge.py": "src/python_bridge.py",
              "PORTABLE.md": "cli/PORTABLE.md", "README.md": "cli/PORTABLE.md"})
with ZipFile(sys.argv[1], "w", ZIP_DEFLATED) as z:
    for name, source in files.items():
        z.write(root / source, "FlatFLAC/" + name)
    for package in ("src", "cli"):
        z.writestr(f"FlatFLAC/{package}/__init__.py", "")
    z.writestr("FlatFLAC/requirements.txt", "numpy>=1.23\nsoundfile>=0.12\n")
