# FlatFLAC 1.4.0 native CLI

**English** | [简体中文](CLI_SPEC_v1.4.zh-CN.md)

The encoder makes lossy listening copies in standard FLAC. The input is buffered for whole-track allocation. Use a different output path and keep the master.

## Quality and rate

- `--auto compact|balanced|quality` targets 50, 55 or 60 dB respectively. `--snr D` sets a custom target. SNR uses the ratio of the summed signal and error energies over the entire track, including both channels. Quiet sections may have a different local SNR.
- `--bitrate K` specifies a core byte ceiling. It is mutually exclusive with `--snr` and `--auto`. When a quality target also has a `--max-bitrate K` limit, the byte ceiling takes priority. Report the achieved SNR.
- For a positive limit, `budget_bytes = round(K * 1000 * duration_seconds / 8)` with half bytes rounded up. `core_bytes` covers the four-byte marker, the 38-byte STREAMINFO block including its header and all final FLAC frames. Optional metadata, seek points, covers and tags count toward file size separately. With no ceiling the JSON budget is zero.
- After candidate selection the encoder measures actual packet sizes, revisits the allocation when necessary and checks the reframed core before writing. An infeasible encode returns an error. `--keep-smaller` can retain the original file instead of the encode. Omit this option when auditing output budgets.
- `--compat` or `--fixed-blocksize` requests 2048-sample frames with a possible short tail and blocking strategy zero. Try this with older hardware or Android players that reject variable blocks. Default variable framing uses strategy one.

## Final budget correction

For the remaining deficit `b > 0`, let `s > 0` be a candidate packet swap's savings in bytes and `d` the nonnegative increase in weighted distortion. The encoder minimizes `d / min(s, b)` over cached alternatives. Among swaps that each close the deficit, this favors the smallest distortion increase. The final assembled stream still has to pass the byte check.

In `--json` output, `repair_excess_bytes` gives the initial overrun at this step, or zero if no repair was needed or the original was kept. For a capped run, final headroom is `budget_bytes - core_bytes`. Compare `orig_bytes` and `out_bytes` for the actual storage change. The desktop view uses binary units (1 MiB = 1,048,576 bytes).

## Engines

For a CLI directory batch, `-w N` is the total CPU worker budget. The CLI limits `-j` to that budget and the number of inputs, then uses integer division to split the budget. JSON reports the assigned workers per encoded file in `workers`. Verification uses at most the per-file budget and at most eight threads. The GUI distributes any remainder across its concurrent file slots and invokes the CLI separately for each file. CPU worker counts exclude driver, I/O and GUI overhead.

The CLI accepts SNR targets greater than 10 dB and up to 130 dB. GUI custom SNR begins at 30.79 dB. The estimate uses 10 log10(12 / 0.1²) with the uniform quantization approximation. Power-of-two steps, stereo and block constraints, LSB floors and peak limits make the actual minimum signal-dependent.

The x86-64 build requires AVX2, FMA3 and BMI2. It loads libFLAC dynamically. GPU screening uses embedded Vulkan SPIR-V or OpenCL C and the corresponding driver. No GPU SDK is required at runtime.

`--backend auto` uses CPU below 15 seconds. For longer inputs it tries Vulkan, OpenCL and CPU in order. Use `--list-devices` and `--device N` to select hardware. Inspect the actual `backend` in `--json`, as unavailable accelerators can fall back to CPU. Different screening paths may select different frames. Use an explicit CPU backend for controlled comparisons.

Default screening uses a radius of one index. `--equal-screen` widens it to three and separates parity in candidate screening. The study comparison uses `--backend cpu --equal-screen`. GPU estimates only guide screening. Final measurement and bounded LPC refinement are CPU operations. At odd lattice indices the midpoint is (L+R)/2, including its half-LSB component.

## Verification

```sh
flatflac input.wav -o test.flac --backend cpu --equal-screen --bitrate 440 --no-metadata --no-encoder-tag --verify --json
flatflac test.flac --analyze input.wav --json
flac -t test.flac
```

Use `--verify` to decode and audit the written signal in memory. Compare `core_bytes` with a positive `budget_bytes`, and check `new_clips` and `t_viol_samples`. Use `--help` for batch, force, metadata and pipe options.

## Build and regression tests

On Linux, run `bash src/native/build_linux.sh` with GCC or Clang. Provide libFLAC at runtime. The desktop GUI needs PyQt6.

For cross-packaging on Windows, use Python with ziglang 0.14.1, PyInstaller and PyQt6. Set the environment variable `FLATFLAC_DLL` to the absolute path of the x64 DLL. Run `python src/native/build_all.py`. Packages appear under `src/native/dist`. If changing the OpenCL kernel, regenerate its embedded header first with `python src/native/embed_opencl.py`.

Install NumPy and SoundFile for the signal tests. Put flac and optionally FFmpeg on PATH or use `FLAC_TEST_BIN` and `FFMPEG_TEST_BIN`. Only request backends available on the test machine. The test checks that each requested path actually ran.

```sh
python src/native/test_limits.py src/native/flatflac cpu
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python src/native/test_c_cli.py
```

The last two examples use the Windows cross-packaging outputs.
