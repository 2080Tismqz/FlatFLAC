# FlatFLAC 1.4.0 原生 CLI 规格说明

[English](CLI_SPEC_v1.4.md) | **简体中文**

本编码器将音频生成为体积更小的标准 FLAC（RFC 9639）有损试听副本。输入会先缓冲整轨以执行全曲全局分配。**请使用不同的输出路径，务必保留原始无损母带。**

## 质量与码率控制

- `--auto compact|balanced|quality` 分别对应 50、55、60 dB 整曲信噪比目标；`--snr D` 用于指定自定义下限。SNR 按全曲双声道总信号能量与总误差能量之比计算，安静乐段的局部 SNR 会随功率加权有所不同。
- `--bitrate K` 指定核心音频字节上限（与 `--snr` / `--auto` 互斥）。当 `--snr` 或 `--auto` 同时搭配 `--max-bitrate K` 时，码率上限优先，日志会报告实际达成的 SNR。
- 当指定正值码率上限时，`budget_bytes = round(K * 1000 * duration_seconds / 8)`（半字节向上取整）。`core_bytes` 覆盖 4 字节 `fLaC` 魔数、38 字节 `STREAMINFO`（含块头）及全部最终 FLAC 音频帧。标签、封面与 `SEEKTABLE` 另行计入文件体积；未设码率上限时，JSON 中 `budget_bytes` 为 `0`。
- 完成候选选择与精修后，编码器会重新实测最终 FLAC 帧长，必要时调整分配并在写出前再次校验核心流字节数；若约束不可行则返回错误退出。开启 `--keep-smaller` 时，若压缩后未比原 FLAC 更小则原样保留原文件（做严格预算审计时请关闭此项）。
- `--compat`（别名 `--fixed-blocksize`）输出固定 2048 采样点帧（末帧可短）且 `blocking_strategy=0`，适用于不支持变长块的旧型车机、便携播放器或部分 Android 播放器。默认变长帧使用 `blocking_strategy=1`。

## 末步预算修正

当最终核心流超出预算（剩余缺口 `b > 0`）时，记某候选替换帧的字节节省量为 `s > 0`、加权失真增量为 `d >= 0`。编码器在缓存候选中最小化 `d / min(s, b)`——即每个候选最多只按补足当前缺口 `b` 的有效字节计分，在能填平缺口的候选中优先挑选失真增幅最小的一组，并确保最终拼装码流严格通过字节核验。

在 `--json` 输出中，`repair_excess_bytes` 记录末步修正前超出的字节数（无需修复或保留原文件时为 `0`）。受限码率下最终余量为 `budget_bytes - core_bytes`；实际磁盘体积变化请对比 `orig_bytes` 与 `out_bytes`（桌面 GUI 采用二进制单位，1 MiB = 1,048,576 字节）。

## 计算后端与线程调度

- 命令行批处理下，`-w N` 表示全队列共享的 CPU 工作线程总预算；CLI 会把并发文件数 `-j` 限制在总预算与文件数之内，再按整数除法分配给每个并发任务（JSON 的 `workers` 字段记录单曲实际分得的线程数）。`--verify` 核验最多使用单曲线程配额且不超过 8 线程。GUI 会把余数线程分配给并发槽位，并逐曲调用 CLI（线程统计不含驱动、I/O 与界面线程）。
- CLI 接受 `(10, 130]` dB 范围内的 SNR 目标；GUI 自定义 SNR 从 `30.79 dB` 起跳（源自均匀量化 10% 局部 RMS 步长估算 `10 log10(12 / 0.1^2)`，实际最低可达值取决于信号与 2 的幂次步长/满幅约束）。
- 预编译 x86-64 二进制要求 CPU 支持 `AVX2`、`FMA3` 与 `BMI2`，运行时动态加载 `libFLAC`。GPU 粗筛使用内嵌 Vulkan 1.1 SPIR-V 或 OpenCL 1.2 内核及对应系统驱动，无需安装 GPU SDK。
- `--backend auto` 在短于 15 秒的音频上直接走 CPU，更长音频依次尝试 Vulkan → OpenCL → CPU；可通过 `--list-devices` 查看设备并用 `--device N` 指定索引。请检查 `--json` 中的实际 `backend` 字段（不可用加速器会自动回退至 CPU）。不同粗筛路径可能选出略有差异的帧，对照实验请显式指定 `--backend cpu`。
- 默认候选搜索半径为 `±1`；`--equal-screen` 将搜索半径放宽至 `±3` 并区分奇偶档位筛选（论文/科研对照使用 `--backend cpu --equal-screen`）。GPU 估算仅用于粗筛，最终帧长实测与受界 LPC 精修始终在 CPU 上完成；奇数格点上的立体声中点 `(L+R)/2` 完整保留半个 LSB 精度。

## 核验示例

```sh
flatflac input.wav -o test.flac --backend cpu --equal-screen --bitrate 440 --no-metadata --no-encoder-tag --verify --json
flatflac test.flac --analyze input.wav --json
flac -t test.flac
```

开启 `--verify` 会在内存中解码并核对写入信号：检查 `core_bytes <= budget_bytes`（当 `budget_bytes > 0`），并确认 `new_clips == 0`、`t_viol_samples == 0`。完整批处理、强行覆盖、元数据与管道参数见 `flatflac --help`。

## 构建与回归测试

- **Linux 原生编译**：安装 GCC/Clang 与运行时 `libFLAC`，执行 `bash src/native/build_linux.sh`（桌面 GUI 需 `PyQt6`）。
- **Windows 交叉编译与打包**：安装 Python 3.12、`ziglang 0.14.1`、`PyInstaller` 与 `PyQt6`，将环境变量 `FLATFLAC_DLL` 设为 x64 `libFLAC.dll` 的绝对路径后执行 `python src/native/build_all.py`，成品输出至 `src/native/dist`。若修改了 OpenCL 内核，需先运行 `python src/native/embed_opencl.py` 重新生成内嵌头文件。
- **信号与后端回归测试**：需安装 `NumPy` 与 `SoundFile`，并将 `flac`（以及可选的 `ffmpeg`）加入 `PATH`（或设置 `FLAC_TEST_BIN` / `FFMPEG_TEST_BIN`），仅传入本机实际可用的后端名：

```sh
python src/native/test_limits.py src/native/flatflac cpu
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python src/native/test_c_cli.py
```
