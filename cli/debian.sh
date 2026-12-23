#!/bin/sh
set -eu
export LC_ALL=C
VER="1.1.4"
dest=$(mktemp -d)
app="$dest/usr/lib/flatflac"
mkdir -p "$app/bin" "$dest/usr/bin" "$dest/DEBIAN" "$dest/usr/share/doc/flatflac" "$dest/usr/share/man/man1"
python3 cli/stage.py "$app" --linux
gcc -O3 -ffp-contract=off -fPIC -shared src/stats_kernel.c -lm -o "$app/bin/flatflac_kernel.so"
gcc -O3 -fPIC -shared src/vk_backend.c -ldl -o "$app/bin/flatflac_vk.so"
sed '/^#!\[cfg_attr/d; /^#\[cfg(not(test))\]/,/^}/d' src/lattice_kernel.rs > portable.rs
rustc --edition=2021 --crate-type=cdylib -C panic=abort -C opt-level=3 -C strip=symbols portable.rs -o "$app/bin/flatflac_rust.so"
cat > "$dest/usr/bin/flatflac" <<'END'
#!/bin/sh
exec /usr/bin/python3 -EBs /usr/lib/flatflac/flatflac.py "$@"
END
chmod 755 "$dest/usr/bin/flatflac" "$dest"
cat > "$dest/DEBIAN/control" <<END
Package: flatflac
Version: ${VER}-1
Section: sound
Priority: optional
Architecture: amd64
Maintainer: FlatFLAC Maintainers <flatflac@users.noreply.github.com>
Depends: python3 (>= 3.10), python3-numpy, python3-soundfile, libflac12, flac, libc6
Suggests: libvulkan1
Description: Whole-track rate or SNR control for quantized PCM in standard FLAC
 Deterministic CPU and optional Vulkan/OpenCL GPU hybrid RDO preprocessor
 producing 100% standard RFC 9639 FLAC streams with metadata preservation.
END
cp cli/README.md cli/CHANGELOG.md cli/LICENSE "$dest/usr/share/doc/flatflac/"
cp cli/LICENSE "$dest/usr/share/doc/flatflac/copyright"
gzip -9n < cli/flatflac.1 > "$dest/usr/share/man/man1/flatflac.1.gz"
chmod -R a+rX "$dest"
dpkg-deb --root-owner-group --build "$dest" "flatflac_${VER}-1_amd64.deb"
rm -rf "$dest" portable.rs
