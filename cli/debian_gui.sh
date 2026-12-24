#!/bin/sh
set -eu
# Overlay the locally verified FlatFLAC 1.1.2 CLI package, preserving its native libraries.
echo "db9db03d6a04fadef06b596a05381108515d47cc8201da762c360d76a3fcafd0  flatflac_1.1.2-1_amd64.deb" | sha256sum -c -
root=$(mktemp -d)
dpkg-deb -R flatflac_1.1.2-1_amd64.deb "$root"
app="$root/usr/lib/flatflac"
mkdir -p "$app/cli" "$root/usr/share/applications" "$root/usr/share/icons/hicolor/scalable/apps"
cp cli/flatflac_gui.py "$app/cli/"
touch "$app/cli/__init__.py"
cp FlatFLAC-GUI.pyw "$app/"
cp cli/flatflac.py "$app/"
cp src/v11_engine.py src/s20.py src/flac_pack.py "$app/src/"
gzip -9n < cli/flatflac.1 > "$root/usr/share/man/man1/flatflac.1.gz"
cp cli/CHANGELOG.md cli/README.md cli/GUI.md "$root/usr/share/doc/flatflac/"
sed -i 's/^Version:.*/Version: 1.2.0-2/;s/^Depends:.*/&, python3-pyqt6, qt6-qpa-plugins/;s/^Description:.*/Description: FlatFLAC desktop and command-line audio encoder/' "$root/DEBIAN/control"
cat > "$root/usr/bin/flatflac-gui" <<'LAUNCH'
#!/bin/sh
exec /usr/bin/python3 -EBs /usr/lib/flatflac/FlatFLAC-GUI.pyw "$@"
LAUNCH
chmod 755 "$root/usr/bin/flatflac-gui"
cat > "$root/usr/share/applications/flatflac.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=FlatFLAC
Comment=Encode audio with whole-track SNR or bitrate control
Comment[zh_CN]=按整曲信噪比或码率编码音频
Exec=flatflac-gui %f
Icon=flatflac
Terminal=false
Categories=AudioVideo;Audio;
MimeType=audio/flac;audio/x-wav;audio/x-aiff;
DESKTOP
cat > "$root/usr/share/icons/hicolor/scalable/apps/flatflac.svg" <<'SVG'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect width="64" height="64" rx="15" fill="#254aca"/><path d="M12 26v12M20 19v26M28 11v42M36 22v20M52 27v10" stroke="white" stroke-width="4" stroke-linecap="round"/><path d="M44 17v30" stroke="#ffc16b" stroke-width="4" stroke-linecap="round"/></svg>
SVG
desktop-file-validate "$root/usr/share/applications/flatflac.desktop"
chmod -R a+rX "$root"
dpkg-deb --root-owner-group --build "$root" flatflac_1.2.0-2_amd64.deb
