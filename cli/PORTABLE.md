# FlatFLAC 1.2.0 portable CPU edition

**1.2.0 (S24)** Fixed bitrate on CPU and refined GPU now probes missing low quantization indices when many frames hit the search edge. A replacement must use no extra bytes, reduce both weighted and total squared error, and preserve internal mean, P01 and P10 block scores. This can add encoding work. Individual frames can still regress. SNR mode is unchanged.

**1.2.0 refresh (S20)** CPU metering now defaults to 8 workers per track (range 1–16, `--workers`). Saved GUI choices are retained. When a capped SNR target is missed, the encoder can measure missing quantization steps and redistribute bytes. JSON `partial_snr_capped` means SNR improved but remains below target.

**1.2.0** When a bitrate cap prevents the first whole-track SNR allocation from meeting its target, FlatFLAC now searches the measured FLAC packets again. This applies to the CPU backend. Run with --snr or --auto plus --max-bitrate. The JSON reason snr_recovered means that another allocation met the target without increasing the capped audio size. If no guarded solution is found, the bitrate ceiling still takes priority. Explicit bitrate mode, uncapped SNR and --no-gpu-refine keep their previous allocation paths.

The same Python files run on Windows, Linux and macOS with Python 3.10+.
FlatFLAC RDO uses Python and NumPy. There are no bundled executables, GPU kernels or custom compiled extensions.
NumPy, SoundFile, libFLAC and optional PyQt6 use native code. Performance differs from the accelerated builds.

1. Install the FLAC command-line tools and shared library. On Debian use `sudo apt install flac libflac-dev python3-venv`. On macOS use `brew install flac`. On Windows put flac.exe on PATH and set FLATFLAC_LIBFLAC to the absolute path of libFLAC.dll. The same variable accepts a .so or .dylib path on Unix if automatic discovery fails.
2. Extract the ZIP and open a terminal in FlatFLAC. Use a virtual environment and run `python -m pip install -r requirements.txt`.
3. For the GUI also run `python -m pip install PyQt6` and then `python FlatFLAC-GUI.pyw`.

```sh
python flatflac.py --version
python flatflac.py input.flac --auto balanced -o result.flac
python flatflac.py input.wav --snr 60 -o quality.flac
python flatflac.py input.aiff --bitrate 880 -o rate.flac
```

Input can be 16/24-bit mono or stereo at 44.1, 48 or 96 kHz. The 96 kHz restriction has been removed. No resampling is needed. The encoder is lossy. Keep the original. The balanced preset targets 55 dB across the whole track. A bitrate cap takes priority.

To rebuild this ZIP from the source repository run `python cli/build_python.py FlatFLAC-1.2.0-python.zip`.

The GUI saves to Music by default, retaining the stem and numbering conflicts. Pass `--auto-rename` to opt in from the CLI.
