# Changelog

## 1.0.0 (2026-12-22)

- Initial standalone CLI release of **FlatFLAC** (`flatflac`).
- Fixed whole-file `--bitrate` mode with strict budget enforcement, lossless-in-budget preference, and explicit non-zero exit (`3`) on infeasible budgets.
- Whole-track average full-band `--snr` controller with `float64` chunked verification, frame-packet memoization across probes, boundary neighborhood checks, and `p01_db`/`p10_db` diagnostics.
- Calibrated `--auto` presets: `compact` (45 dB), `balanced` (55 dB), `quality` (65 dB).
- Near-lossless low-shift candidate rescue (`k=2`) fixing wide-dynamic solo piano boundary degradation.
- Native C statistics kernel (`flatflac_kernel`) and Rust integer-lattice kernel (`flatflac_rust`) with exact round-half-to-even parity and Mid-Side overflow fallback.
- Atomic temporary-file verification via `flac -s -t` and non-overwriting commit.
- Portable Windows x64 ZIP distribution and Debian 12 amd64 `.deb` package with man page `flatflac(1)`.
