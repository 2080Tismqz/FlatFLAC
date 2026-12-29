<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <a href="README.md">English</a> | <strong>简体中文</strong> | <a href="README.ja.md">日本語</a><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1"><strong>v1.4.1 原生 C11 CLI + 独立桌面 GUI</strong></a> · Windows x64 / Linux x86_64
</p>

<br clear="left"/>

FlatFLAC 是有损 PCM 预处理器，输出任何现有播放器都能直接解码的标准 FLAC（RFC 9639）文件。典型码率 400-600 kbps（比无损 FLAC 省约 50%-70%），具备确定性单样本误差上限、平坦量化（无噪声整形）、可选可逆 DualStream（`.flatflacc`），以及纯 C11 AVX2 / Vulkan / OpenCL 后端。

> 默认有损处理。请保留无损源文件，或开启 `--dualstream` 并同时保留 `.flac` 和 `.flatflacc`。

[发行版下载 (v1.4.1)](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1) · [在线 ABX 盲测](https://2080tismqz.github.io/FlatFLAC/) · [GUI 使用说明](cli/GUI.zh-CN.md) · [CLI 规格书](docs/CLI_SPEC_v1.4.zh-CN.md) · [双流格式规范](docs/DUALSTREAM_FORMAT.zh-CN.md) · [设计笔记](docs/DESIGN_NOTES.zh-CN.md) · [更新日志](CHANGELOG.md)

---

## 安装

从 [GitHub Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1) 按平台下载对应包：

| 平台 | 文件包 | 体积 | 说明 |
|---|---|---:|---|
| Windows x64（GUI + CLI） | `flatflac-1.4.1-win64-standalone.zip` | 22.9 MiB | 绿色独立包（含 `FlatFLAC-GUI.exe` 与 `flatflac.exe`），无需安装 Python / Qt |
| Windows x64（仅 CLI） | `flatflac-1.4.1-win64-cli.zip` | 0.4 MiB | 原生 `flatflac.exe` + `libFLAC.dll` |
| Debian / Ubuntu（GUI + CLI） | `flatflac-desktop_1.4.1-1_amd64.deb` | 0.17 MiB | `sudo apt install ./flatflac-desktop_1.4.1-1_amd64.deb` |
| Debian / Ubuntu（仅 CLI） | `flatflac_1.4.1-1_amd64.deb` | 0.14 MiB | 服务器无头版，无 X11 / Qt / Vulkan 强制依赖 |
| 通用 Linux（x86_64） | `flatflac-1.4.1-linux-amd64.tar.gz` | 0.17 MiB | 便携二进制包（需 glibc 2.28+ 与系统 `libFLAC`） |

**运行要求：** 需要支持 `x86-64-v3`（AVX2 + FMA3 + BMI2）的 CPU。GPU 加速在运行时动态加载 Vulkan 1.1 或 OpenCL 1.2，无需安装任何 GPU SDK。

---

## 桌面 GUI

![FlatFLAC 1.4.1 GUI](docs/gui-zh.png)

**双流文件保护。** 编码时自动校验主文件和校正数据。逐样本还原须保留两份文件。即使传入 `--force`，也不会替换任一已有目标。可改用新名称或 `--skip-existing`，GUI 会给两个文件统一编号。

- **队列与体积对比：** 支持拖入文件或文件夹，实时展示单曲与总计的压缩前后体积；鼠标悬停体积可看精确字节数，悬停码率可看核心流预算与余量。
- **安全导出：** 默认输出到 `flatflac_output`，遇到同名文件会在开始前统一弹窗预览自动编号；双击队列行可直达源文件所在目录，点击 **打开输出** 直达导出目录。
- **档位与硬件切换：** 一键切换预设（`50 / 55 / 60 dB`、自定义 SNR 或指定码率上限）、**兼容 (2048)** 开关（适配老旧设备），以及 `自动 / CPU / GPU (Vulkan / OpenCL)` 按显卡名称选卡。
- **双流恢复页：** 可选生成 `.flatflacc` 副流，支持 CRC-32 / SHA-256 / MD5 核对与一键无损还原（继承标签/封面的 FLAC 或 WAV）。
- **内置极速质检页：** 拖入成品与无损原文件即可完成进程内解码、失真、削波与误差边界核验。

---

## CLI 快速上手

```sh
# 1. 单文件压缩（默认 55 dB 平衡档，保留标签/封面/SEEKTABLE，并执行 MD5 与边界核验）
flatflac input.flac -o output.flac --auto balanced --verify

# 2. 兼容模式（严格固定 2048 采样点帧，适配老旧车机、便携播放器与部分 Android App）
flatflac input.flac -o output.flac --auto balanced --compat --verify

# 3. 目录递归批处理（4 路并发 + 跳过已存在 + 未变小则原样保留）
flatflac music_in/ -o music_out/ -r -j 4 --auto balanced --skip-existing --keep-smaller

# 4. 挂接 FFmpeg 管道（内部自动缓冲整曲后再做全局码率分配）
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# 5. 独立失真与合规质检（AVX2 核心计算仅约 9–15 ms）
flatflac output.flac --analyze input.flac --json

# 6. DualStream 可逆双流归档（.flac + .flatflacc，内置 CRC-32 + SHA-256 + MD5 强核对）
flatflac input.flac -o song.flac --auto balanced --dualstream --verify
flatflac --verify-pair song.flac --json
flatflac --restore song.flac -o restored.flac   # 或 -o restored.wav
```

### 常用参数

| 参数 | 默认值 | 作用说明 |
|---|---|---|
| `--auto <preset>` | `balanced` | 整曲信噪比预设：`compact` (50 dB)、`balanced` (55 dB)、`quality` (60 dB) |
| `--snr <dB>` | — | 自定义整曲 SNR 下限（10–130 dB，实际结果可能略高于目标） |
| `--bitrate <kbps>` | — | 核心音频流平均码率上限（十进制 kbps，`> 32`；与 `--auto`/`--snr` 互斥） |
| `--max-bitrate <kbps>` | — | 搭配 `--auto` / `--snr` 使用的封顶码率（超限时码率上限优先） |
| `--compat` | 关闭 | 严格固定 2048 块长（`blocking_strategy=0`），避免变长帧解码兼容问题 |
| `--backend <mode>` | `auto` | `auto` / `cpu` / `vulkan` / `opencl`（`auto` 在 `< 15 s` 短曲走 CPU，长曲按 Vulkan → OpenCL → CPU 探测） |
| `--device <idx>` / `--list-devices` | `0` | 指定 GPU 编号，或以 JSON 输出检测到的 CPU/GPU 设备列表 |
| `-r`, `-j <N>`, `-w <N>` | `1`, 最多 `8` | 递归目录处理、并发文件数、以及所有并发任务共享的 CPU 总线程数 |
| `--verify` / `--analyze <ref>` | 关闭 | 进程内 `libFLAC` CRC+MD5 解码 + 多线程 AVX2 失真/削波/单样本误差界核验 |
| `--dualstream`, `--correction <path>` | 关闭 | 额外生成可逆 `.flatflacc` 校正副流（主 `.flac` 逐字节不变），内置 CRC-32 + SHA-256 + MD5 |
| `--verify-pair <main>`, `--restore <main>` | — | 校验 `.flac` + `.flatflacc` 摘要并逐样本无损还原为 `.flac`（继承标签/封面）或 `.wav` |
| `--skip-existing`, `--keep-smaller`, `--in-place`, `-f`/`--force`, `--dry-run` | 关闭 | 批处理安全开关（`--keep-smaller` 在成品未更小时原样拷贝无损原文件） |
| `--no-metadata`, `--no-encoder-tag`, `--json`, `-q` | 关闭 | 元数据控制、向 `stdout` 输出 JSON/NDJSON 统计（日志均走 `stderr`） |

### 输入输出与安全边界

- **原生格式：** 支持 44.1 / 48 / 96 kHz 的 16/24-bit 单声道/立体声 FLAC、WAV、AIFF（不支持的格式退出码为 `2` 并打印可直接复制的 `ffmpeg` 管道命令；安全兼容 FLAC 末尾残留的 ID3v1/APEv2 标签字节）。
- **原子写入与元数据：** 先写同目录 `.flatflac.tmp` 再原子替换（`Ctrl+C` / `SIGTERM` 自动清理残余文件）；完整复制标签、ReplayGain、封面与 Cuesheet，重建合法 `SEEKTABLE`，同时记录 `ENCODER` / `ENCODER_ORIG`。
- **防二次压缩：** 自动识别并拦截经 FlatFLAC 或 lossyWAV 处理过的文件（除非加 `--force`），且不会误伤 16-in-24 / 20-in-24 常量零填充的无损母带。
- **码率预算范围：** `--bitrate` 与 `--max-bitrate` 严格约束 42 字节 FLAC 头部加全部音频帧（`--json` 中的 `core_bytes` 与 `budget_bytes`），元数据、封面与 `SEEKTABLE` 另计。
- **退出码：** `0` 正常 · `2` 参数/格式错误或防二次压缩拦截 · `3` 编码或校验失败 · `4` I/O 错误或信号中断 · `5` 批处理部分失败。

---

## 工作原理

1. **整曲全局码率分配：** 读入整首音频，按功率加权失真在全曲统一分配比特，既避免安静乐段动态塌陷，又严格守住单样本误差上限且不引入新削波。
2. **棋盘格立体声量化：** 在和/差（Mid/Side）空间对立体声采样对做舍入，使 FLAC 原生中/侧编码与逐子帧 `wasted_bits` 尾随零剥离完美对齐，避免独立左右声道舍入带来的奇偶耦合损耗。
3. **标准 FLAC 变长分帧与精修：** 在 RFC 9639 Streamable Subset 范围内搜索可变块长（512–4608 采样点，`--compat` 下固定 2048），叠加多窗切趾与受界残差精修，并在落盘前按实际编码帧长复核预算。
4. **CPU / GPU 混合粗筛：** 长于 15 秒的曲目自动调用内嵌 Vulkan 1.1 或 OpenCL 1.2 着色器加速候选粗筛，最终帧长实测、精修与 MD5 校验始终由 CPU `libFLAC` 完成。科研复现可使用 `--backend cpu --equal-screen` 启用更宽的 `±3` 候选搜索。

完整算法、双流编码细节、消融数据与 JSON 字段说明见 [docs/CLI_SPEC_v1.4.zh-CN.md](docs/CLI_SPEC_v1.4.zh-CN.md)、[docs/DUALSTREAM_FORMAT.zh-CN.md](docs/DUALSTREAM_FORMAT.zh-CN.md) 与 [docs/DESIGN_NOTES.zh-CN.md](docs/DESIGN_NOTES.zh-CN.md)。

---

## 基准实测

以下实测均为 `0` 核心预算超限、`0` 新增削波、`0` 误差越界，100% 通过 `flac -t`。

### 1. 公开音频基准（18 段公开片段 + 10 首全长公开曲目）

测试集为公开音源：18 段片段（12 段 EBU SQAM 16b/44.1k、2 段 Open Goldberg 24b/96k、4 段 Live Music Archive 24b/96k）与 10 首全长曲（40.2 分钟：5 首 MUSDB18-HQ 16b/44.1k + 5 首 Live 24/96），对比单遍流式 WavPack Hybrid（`-h -x`）和 lossyWAV + FLAC -8 的关闭整形（`-s0`、`-s o`）与开启整形模式。数值为逐曲均值共同重叠区间 BD-Rate（负值表示 FlatFLAC 更省码率；`[n]` 为部分重叠曲数；[外部对比 CSV](benchmarks/public_external_v140.csv)、[内部消融 CSV](benchmarks/public_internal_v140.csv)）：

| 数据集 | 对比基线 | 加权失真 | 0–20 kHz 带内 | 弱段 P10 | 4–20 kHz LSD |
|---|---|---:|---:|---:|---:|
| **18 段公开片段** *(n=17)* | WavPack（关闭整形 `-s0`） | **−13.00%** | **−7.67%** | **−15.84%** | **−0.25%** |
| **18 段公开片段** *(n=17)* | WavPack（开启整形 `--use-dns`） | **−17.17%** | **−15.06%** | **−19.66%** | +1.74% |
| **18 段公开片段** *(n=17)* | lossyWAV（关闭整形 `-s o`） | **−18.41%** | **−15.04%** | **−21.43%** | **−6.18%** |
| **18 段公开片段** *(n=17)* | lossyWAV（开启整形） | **−25.77%** | **−25.38%** | **−28.19%** | +1.19% |
| **5 首 MUSDB18-HQ** *(16b/44.1k)* | WavPack（关闭整形 `-s0`） | **−7.29%** | **−5.56%** | **−10.47%** | +4.49% |
| **5 首 MUSDB18-HQ** *(16b/44.1k)* | WavPack（开启整形 `--use-dns`） | **−10.95%** | **−10.27%** | **−13.77%** | +12.42% |
| **5 首 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV（关闭整形 `-s o`） | **−21.28%** | **−20.92%** | **−26.18%** | **−7.45%** |
| **5 首 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV（开启整形） | **−27.74%** | **−28.28%** | **−31.92%** | **−0.89%** |
| **5 首 Live 24/96** | WavPack（关闭整形 `-s0`） | **−7.67%** | +0.68% | **−12.65%** | +1.45% |
| **5 首 Live 24/96** | WavPack（开启整形 `--use-dns`） | **−13.72%** | +4.05% | **−18.36%** | **−0.25%** |
| **5 首 Live 24/96** | lossyWAV（关闭整形 `-s o`） | **−22.69%** `[4]` | **−8.59%** `[4]` | **−22.84%** `[2]` | **−7.31%** `[5]` |
| **5 首 Live 24/96** | lossyWAV（开启整形） | **−28.82%** `[2]` | **−21.55%** `[4]` | **−26.97%** `[1]` | +9.42% `[5]` |

<p align="center">
  <img src="docs/assets/benchmarks_v140.png" alt="FlatFLAC v1.4.0 在 MUSDB18-HQ 上的率失真曲线与局部 SNR 表现" width="96%" />
</p>

- 在含大段安静底噪和对白的 24-bit/96 kHz 现场录音上，整曲功率加权会把码率倾向弱音段（P10 省 `12.65%-18.36%`），未加权整曲带内码率相对 WavPack 高 `+0.68%` / `+4.05%`。相对开启噪声整形的 WavPack，MUSDB18-HQ 上 4-20 kHz LSD 为 `+12.42%`，在 12 段 SQAM 60% 预算下净差值中有 99.4% 来自低于 `-80 dBFS` 的弱频点。
- 模块拆分（对比固定 2048 方格基线）：棋盘格立体声量化在两组测试集上均省 `-0.86%` 加权码率，关闭侧声道模式后为 `+0.09%` / `0.00%`。完整 `--compat` 省 `-1.59%` / `-0.93%`，变块长省 `-3.11%` / `-1.67%`。
- 10 首全长公开曲 CPU 速度：中位 23.7x RT（默认 `±1` 变块长）、44.0x RT（`--compat` 固定 2048）、10.4x RT（`--equal-screen`）。

### 2. 本地速度（`--snr 55`）、曲库压缩率与 DualStream

- **测试机：** Intel Xeon E-2176M @ 2.70 GHz（6C/12T）、48 GB DDR4-2667、NVIDIA Quadro P2000 Max-Q（4 GB，驱动 582.99）、Windows 11 LTSC 24H2（Build 26100.10251）。实际速度随 CPU、GPU、内存带宽和驱动不同。
- **4 首全长曲（`--snr 55 --verify`，共 23 分钟，编码倍率与输出码率；[CSV](benchmarks/throughput4_v140.csv)）：**

| 曲目 | 规格 | 无损 `FLAC -8` | CPU AVX2 | Vulkan | OpenCL | `--compat`（VK / CPU） |
|---|---|---:|---:|---:|---:|---:|
| 贝多芬《悲怆》第一乐章 | 16b / 44.1k | 461.1k | 24.5× (`256.2k`) | **34.6× (`256.1k`)** | 32.6× (`256.1k`) | **39.2×** / 37.0× (`260.9k`) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 43.8× (`396.4k`) | **44.9× (`396.4k`)** | 42.4× (`396.4k`) | 76.6× / **83.2×** (`399.9k`) |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 38.0× (`506.7k`) | **44.2× (`506.2k`)** | 41.3× (`506.2k`) | 76.5× / **82.7×** (`510.9k`) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 45.2× (`436.1k`) | **50.4× (`435.7k`)** | 42.3× (`435.7k`) | **79.2×** / 66.7× (`438.4k`) |

- **独立 `--analyze`：** 4 首曲目 AVX2+FMA3 计算耗时 9.5-45.9 ms（含双文件 `libFLAC` 解码共 0.45-1.41 秒）。
- **22 首曲库（`--auto balanced`，55 dB）：** 平均码率从 `FLAC -8 (block 4096)` 的 1,403.6 kbps 降至 454.2 kbps（总码率 `-67.6%`，逐曲均值 `65.1%`，单曲 `44.4%-79.1%`；[CSV](benchmarks/private_benchmark.csv)、[块长对照](benchmarks/block_size.csv)）。
- **DualStream（`.flatflacc`，`--snr 55`）：** 双流合计相对 `FLAC -8` 为 `+0.76%`（16-in-24）、`+2.3%-4.0%`（常规 44.1k/48k）、`+9.8%-13.9%`（安静原声 / 96k）；含完整核对还原速度 61-176x RT（WAV）/ 30-94x RT（无损 FLAC）（[设计笔记](docs/DESIGN_NOTES.zh-CN.md#9-v141单声道满幅认证与可逆-dualstreamflatflacc)）。

---

## 在线 ABX 试听

6 组公开 EBU SQAM 音频的 Web Audio 原生 FLAC 盲测页：https://2080tismqz.github.io/FlatFLAC/

---

## 适用边界

- **什么时候该用 Opus：** FlatFLAC 面向 400–600 kbps 且要求标准 FLAC 生态兼容的场景；若不需要 FLAC 兼容、追求 128–256 kbps 极小体积，请直接使用 Opus。
- **依赖 FLAC 语法（不适配 ALAC）：** 压缩收益依赖 FLAC 逐子帧 `wasted_bits` 右移机制；标准 ALAC 无此字段，做 `2^s` 量化反而增大体积（见[技术分析](docs/DESIGN_NOTES.zh-CN.md#6-为什么-flatflac-不适配标准-alac)）。
- **硬件与采样率范围：** 预编译 x86_64 二进制要求 AVX2+FMA3+BMI2（`x86-64-v3`），原生支持 44.1 / 48 / 96 kHz 的 16/24-bit 单/双声道 PCM。

---

## 从源码构建与测试

```sh
# Linux x86_64 原生编译（需 gcc/clang 与运行时 libflac，无需 Vulkan/OpenCL SDK）
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 一键打包（需 Python 3.12、ziglang、PyQt6、PyInstaller，设置 FLATFLAC_DLL）
python src/native/build_all.py

# 回归测试
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python tests/test_dualstream.py
```

## 开源协议

源码采用 [Apache License 2.0](LICENSE) 开源。[docs/audio/](docs/audio/README.md) 下的 EBU Tech 3253 (SQAM) 第三方测试素材不在 Apache-2.0 授权范围内，仅用于非商业评测与盲测演示（详见 [NOTICE](NOTICE)）。
