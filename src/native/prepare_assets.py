"""Generate multi-resolution FlatFLAC 1.4.0 icon assets (.ico, .png, .rc) from uploaded icon."""
from pathlib import Path
from PIL import Image

import sys
SRC_ICON = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[2] / "docs/assets/icon.png"
ASSETS = Path(__file__).resolve().parents[2] / "cli/assets"
ASSETS.mkdir(parents=True, exist_ok=True)

img = Image.open(SRC_ICON).convert("RGBA")
for sz in (32, 64, 128, 256):
    img.resize((sz, sz), Image.Resampling.LANCZOS).save(ASSETS / f"flatflac_{sz}.png")

img.save(
    ASSETS / "flatflac.ico",
    format="ICO",
    sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)],
)

rc_cli = """1 ICON "flatflac.ico"

1 VERSIONINFO
FILEVERSION 1,4,0,0
PRODUCTVERSION 1,4,0,0
FILEFLAGSMASK 0x3fL
FILEFLAGS 0x0L
FILEOS 0x40004L
FILETYPE 0x1L
FILESUBTYPE 0x0L
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904b0"
    BEGIN
      VALUE "CompanyName", "FlatFLAC Project"
      VALUE "FileDescription", "FlatFLAC 1.4.0 Native C11 CLI"
      VALUE "FileVersion", "1.4.0.0"
      VALUE "InternalName", "flatflac"
      VALUE "LegalCopyright", "Apache-2.0"
      VALUE "OriginalFilename", "flatflac.exe"
      VALUE "ProductName", "FlatFLAC"
      VALUE "ProductVersion", "1.4.0"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
"""

rc_gui = rc_cli.replace("FlatFLAC 1.4.0 Native C11 CLI", "FlatFLAC 1.4.0 Desktop GUI") \
               .replace("flatflac.exe", "FlatFLAC-GUI.exe") \
               .replace('"flatflac"', '"FlatFLAC-GUI"')

(Path(__file__).parent / "flatflac_cli.rc").write_text(rc_cli, encoding="utf-8")
(Path(__file__).parent / "flatflac_gui.rc").write_text(rc_gui, encoding="utf-8")
print("Generated icon & RC assets in:", ASSETS)
for p in sorted(ASSETS.iterdir()):
    print(f"  {p.name:20s} {p.stat().st_size:8,d} B")
