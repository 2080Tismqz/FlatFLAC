#!/bin/sh
set -eu
export LC_ALL=C
dest=$(mktemp -d)
app="$dest/usr/lib/flatflac"
mkdir -p "$app/bin" "$dest/usr/bin" "$dest/DEBIAN" "$dest/usr/share/doc/flatflac" "$dest/usr/share/man/man1"
python3 cli/stage.py "$app" --linux
gcc -O3 -ffp-contract=off -fPIC -shared src/stats_kernel.c -lm -o "$app/bin/flatflac_kernel.so"
# Link the platform Rust runtime (including its panic personality).
sed '/^#!\[cfg_attr/d; /^#\[cfg(not(test))\]/,/^}/d' src/lattice_kernel.rs > portable.rs
rustc --edition=2021 --crate-type=cdylib -C panic=abort -C opt-level=3 -C strip=symbols portable.rs -o "$app/bin/flatflac_rust.so"
cat > "$dest/usr/bin/flatflac" <<'END'
#!/bin/sh
exec /usr/bin/python3 -EBs /usr/lib/flatflac/flatflac.py "$@"
END
chmod 755 "$dest/usr/bin/flatflac" "$dest"
cat > "$dest/DEBIAN/control" <<'END'
Package: flatflac
Version: 1.0.0-1
Section: sound
Priority: optional
Architecture: amd64
Maintainer: FlatFLAC Research <flatflac@localhost.invalid>
Depends: python3 (>= 3.10), python3-numpy, python3-soundfile, libflac12, flac, libc6
Description: Whole-track rate or signal-to-noise control for stereo PCM
 Lossy preprocessing with standard FLAC decoding. No model required.
END
cp cli/README.md cli/CHANGELOG.md cli/LICENSE "$dest/usr/share/doc/flatflac/"
cp cli/LICENSE "$dest/usr/share/doc/flatflac/copyright"
gzip -9n < cli/flatflac.1 > "$dest/usr/share/man/man1/flatflac.1.gz"
chmod -R a+rX "$dest"
dpkg-deb --root-owner-group --build "$dest" flatflac_1.0.0-1_amd64.deb
dpkg-deb -x flatflac_1.0.0-1_amd64.deb check
export PYTHONPATH=$PWD/check/usr/lib/flatflac:$PWD/deps/usr/lib/python3/dist-packages
export PATH=$PWD/deps/usr/bin:$PATH
python3 cli/qa.py
