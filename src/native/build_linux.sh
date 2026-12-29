#!/usr/bin/env bash
# Native Linux x86_64 source build script for FlatFLAC 1.4.1 (GCC / Clang, zero external SDKs)
# Runtime deps: libflac12 | libflac14 | libflac8 (required); libvulkan1, ocl-icd-libopencl1 (optional)
set -euo pipefail

CC="${CC:-cc}"
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="${1:-$DIR/flatflac}"

echo "[FlatFLAC 1.4.1] Building native Linux x86_64 binary with $CC..."
"$CC" -std=c11 -O3 -mavx2 -mfma -mbmi2 -fno-math-errno -D_GNU_SOURCE -s \
    -I"$DIR" \
    "$DIR/main.c" "$DIR/dualstream.c" \
    "$DIR/flatflac_io.c" \
    "$DIR/flatflac_engine.c" \
    "$DIR/flatflac_dag_ocl.c" \
    "$DIR/avx2_dag_kernel.c" \
    "$DIR/flatflac_dag_vk.c" \
    -o "$OUT" -lm -ldl -lpthread

echo "[FlatFLAC 1.4.1] Built $OUT ($(stat -c%s "$OUT") bytes)"
"$OUT" --version
