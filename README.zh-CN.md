# FlatFLAC

**1.2.0 (S24)** CPU 与精修 GPU 的定码率模式会在大量帧触及搜索下界时补测较细的量化档。仅在字节数不增加、加权及总平方误差均降低、内部块均值与 P01、P10 均不退步时采用。编码可能变慢，个别帧仍可能退步。定 SNR 模式沿用原逻辑。

**1.2.0 更新（S20）** 每首歌的 CPU 探测线程默认 8，可用 `--workers` 设置 1 至 16，GUI 保留已保存的选择。整曲 SNR 受码率上限约束时，编码器会尝试补测缺失的量化档位并重新分配字节。JSON 中的 `partial_snr_capped` 表示 SNR 有改善但仍未达标。GPU 精修超预算时会补测候选并重试。

**1.2.0** 使用 --snr 或 --auto 配合 --max-bitrate 时，若首次分配未达到整曲 SNR 目标，CPU、Vulkan 和 OpenCL 精修路径会在已实测的 FLAC 帧包中重新分配。JSON 中的 snr_recovered 表示在不增加封顶音频大小的前提下达标。未找到满足保护条件的解时，仍优先遵守码率上限。单独指定码率、未封顶的 SNR 及关闭 GPU 精修时沿用原分配逻辑。

[English](README.md) | **简体中文** | [日本語](README.ja.md)

**[CLI + GUI 1.2.0](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0)** · Windows x64 / Debian 12 amd64 · [GUI.md](cli/GUI.md)

**GUI 默认输出到系统音乐目录**，保留原文件名，扩展名为 .flac。重名时自动添加 ` (1)`、` (2)`，批量保留相对目录。CLI 可选 `--auto-rename`。两端均支持原生 96 kHz。

拖入文件或文件夹，选择平均码率或整曲 SNR。45、55、65 dB 三档按整曲所有声道的总信号能量与总误差能量计算。启用码率上限时，优先满足上限。**处理有损，请保留原件。**

[FlatFLAC-1.2.0-python.zip](https://github.com/2080Tismqz/FlatFLAC/releases/download/v1.2.0/FlatFLAC-1.2.0-python.zip) · [跨平台 Python CPU 版与依赖安装](cli/PORTABLE.md)

![FlatFLAC GUI](docs/gui-zh.png)

面向标准 `libFLAC -8`（RFC 9639）的确定性、零权重整数率失真（RDO）预处理器，支持 Vulkan Compute / OpenCL GPU 混合加速。  
在保持 **100% 标准 `.flac` 原生解码兼容**与完整元数据/封面搬运的前提下，相对无标签 `libFLAC -8`（`block 4096`，FlatFLAC 采用 `block 2048`）缩小立体声 16/24-bit 文件体积 **42%–78%**（22 首曲目 55 dB SNR 平均ビットレート码率降低 **67.3%**）；`--snr 55` 吞吐达 **`29–38× RT`（CPU）** 与 **`44–56× RT`（Vulkan GPU 精修模式，相对纯 CPU 码率差仅 `0.00%–0.04%`；`--no-gpu-refine` 极速模式达 `67–82× RT`）**。

- **发行版下载（Win64 ZIP / Debian 12 `.deb`）**：https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0
- **在线公开集 ABX 盲测（EBU SQAM）**：https://2080tismqz.github.io/FlatFLAC/
- **CLI 与 GPU 规格书（`v1.1`）**：[docs/CLI_SPEC_v1.1.md](docs/CLI_SPEC_v1.1.md) · **设计笔记与消融**：[docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## 快速上手与 CLI 契约

从 [Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0) 获取预编译发行版：
- **Windows x64** · `FlatFLAC-1.2.0-win64.zip` — 完整解压后双击 `FlatFLAC-GUI.exe`。命令行使用 `flatflac.exe`。
- **Debian 12 (amd64)** · `sudo apt install ./flatflac_1.2.0-3_amd64.deb` — 从应用菜单打开 FlatFLAC，或运行 `flatflac-gui`。

```sh
# 单文件处理（自动搬运标签、ReplayGain、封面并重建合法 SEEKTABLE）
flatflac input.flac -o output.flac --auto balanced

# 目录递归批处理 + GPU 常驻上下文 + 并发与安全防呆
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# 挂接 FFmpeg 标准流管道（内部自动缓冲整轨至内存/临时文件再做全局 RDO）
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac
```

| 参数 | 含义与单位 | 范围 / 预设 | 回退与退出行为 |
|---|---|---|---|
| `--auto` / `--snr` | 整曲全频 SNR 下限，单位 dB（解码流 `float64` 实算校验） | `compact` (45 dB)、`balanced` (55 dB)、`quality` (65 dB) 或自定义 `> 0`；可配 `--max-bitrate` 封顶 | 选最小达标文件；精确无损/静音上报 `exact=true, snr_db=null` |
| `--bitrate` | 整曲平均码率上限，十进制 kbps（`bytes <= round(kbps * 125 * frames / sr)`） | `> 0`（与 `--snr`/`--auto` 互斥） | 无损在预算内优先无损；不可行退出 `3` 且不落盘 |
| `--backend` | R-D 估算后端（`--device <idx>`、`--no-gpu-refine`） | `auto`（默认）、`cpu`、`vulkan`、`opencl` | `auto` 短曲 `< 30 s` 走 CPU，长曲/批量自动依次尝试 Vulkan → OpenCL → CPU；GPU 默认开启 `--gpu-refine`；若 `--no-gpu-refine` 解码后 SNR 复核未达标，打印警告并自动回退 `--gpu-refine` → `--backend cpu` |
| 批处理与脚本 | `-r`、`-j N`、`--skip-existing`、`--keep-smaller`、`--in-place`、`--no-metadata`、`--force`、`--dry-run`、`--json` | `stdout` 仅输出音频（`-o -`）或 JSON/NDJSON；进度/日志走 `stderr` | 退出码：`0` 成功、`2` 参数/格式/防二次压缩拦截、`3` 预算/RDO 失败、`4` I/O 或信号中断、`5` 批量部分失败 |

**输入输出边界（Contract）：** 原生支持 44.1 / 48 / 96 kHz 的 16/24-bit 单声道/立体声 FLAC、WAV、AIFF（遇到 ALAC、WavPack、32-bit float、多声道或 192 kHz 直接退出 `2` 并在 `stderr` 打印可直接复制的 `ffmpeg` 管道转码命令）。永远先写 `<name>.flac.flatflac.tmp` 经 `flac -s -t` 校验后原子替换；捕获 `SIGINT`/`SIGTERM` 自动清理残留临时文件；默认完整搬运元数据/封面并写入 `ENCODER`（原值保留至 `ENCODER_ORIG`），检测到已处理标签或帧间变化的 `wasted_bits > 0`（`min_wb != max_wb`，16-in-24 / 20-in-24 常量零填充无损盘绝不误报）时默认拦截二次压缩（需 `--force` 放行）。

---

## 算法与 CPU/GPU 混合加速

1. **整数格点量化（C + Rust，0 参数）**：每 2,048 样本帧映射至 `2^s` 整数格点，在独立 L/R 与精确整数 Mid-Side 间逐帧切换（溢出自动回退 L/R），无心理声学噪声整形。
2. **R-D 查表估算（CPU 或 Vulkan / OpenCL GPU）**：
   - `--backend cpu`：跨轮 `(frame_idx, k)` 帧包缓存 + Rust 毫秒级割线定界 + 内存直接 λ 二分求解（`--snr 55` 仅需约 9 遍 `libFLAC -8`，跨平台 `max_abs_diff = 0` 确定性复现）。
   - `--backend vulkan` / `opencl`：GPU 单次调度并行算出全部 `(frame, k)` 的精确 64 位整数 MSE（与 Rust 核误差 `0.000e+00`，零 FP64）与 `min(LPC-8, FIXED-2, FIXED-3, verbatim)` Rice 比特估算；默认开启 `--gpu-refine` 仿射校准 + Top-3 稀疏边界 `libFLAC -8` 精修（相对纯 CPU 码率差仅 `0.00%–0.04%`，直接复用已缓存帧包零二次重编；加 `--no-gpu-refine` 可切回 `67–82× RT` 极速单遍模式，若解码复核不达标则自动告警并回退 `--gpu-refine` → `--backend cpu`）。
3. **整曲拉格朗日分配（α = 0.8）** + **近无损低移位补救**（`k = 2`，专治宽动态独奏钢琴边界退化）。

*（详见 [docs/CLI_SPEC_v1.1.md](docs/CLI_SPEC_v1.1.md) 与 [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)。）*

---

## 基准实测

*以下全部为客观指标数据，暂不做听感透明结论。*

### 1. 6 首未见封存母带 vs. WavPack Hybrid & lossyWAV
4×24-bit + 2×16-bit（44.1/48 kHz），严格在共同质量重叠区间做 PCHIP BD-Rate 积分、零外推（负值表示 FlatFLAC 码率更低）：

| 对照基线 | 0–20 kHz 带内 | 全频 SNR | SegSNR | 弱段 P10 | 极弱 P01 | 高频 LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs. lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

- **HF LSD 偏高原因（`+16.79%` / `+18.25%`）**：**并非**高频滚降或低通切频。HF LSD 是对数比值误差指标（越低越好），对近乎静音的频段与大音量主频段赋予相近权重；相对 WavPack 的净差距中有 **95.84%** 来自 **12–20 kHz 且低于 −80 dB 的微弱谷值**，系平坦量化底噪拉高了对数比值（在研究分支的 6 首公开 24-bit/96 kHz 子集上，相对 WavPack 的 HF LSD 反而为 **−7.29%**；[分解图](docs/assets/joint.png)）。高频听感可直接通过 [Open ABX 盲测](https://2080tismqz.github.io/FlatFLAC/) 验证。

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="6 首未见封存母带 0-20 kHz 带内 SNR 率失真曲线" width="90%" />
</p>

### 2. 整曲分配 vs. 局部分块预算
在 24-bit/48 kHz 人声曲 440 kbps 下，在完全相同的 `libFLAC -8`、L/R+M/S 候选集与 α = 0.8 条件下，整曲分配相比 5.46 秒局部分块预算单变量提升 **+8.83 dB** 全频 SNR（`52.59` vs. `43.76 dB`；相对更早的仅 L/R + `libFLAC -5` 局部基线 `43.27 dB` 提升 **+9.32 dB**）：

<p align="center">
  <img src="docs/assets/allocation.png" alt="整曲预算分配与 5.46 秒分块预算对比" width="86%" />
</p>

### 3. 吞吐与私有曲库实测（`--snr 55`，CPU vs. Quadro P2000 Vulkan GPU）
4 首完整曲目（共 23 分钟，16/24-bit）实测：

| 曲目（`--snr 55`，私有音频不入库） | 规格 | 无标签 `FLAC -8` (`block 4096`) | v1.0 CPU | v1.1.1 CPU（码率） | **v1.1.1 Vulkan 精修**（码率、相对 CPU） |
|---|---|---:|---:|---:|---:|
| 贝多芬《悲怆》第一乐章（钢琴） | 16b / 44.1k | 461.1 kbps | 4.0× RT | 29.5× RT (`266.1k`) | **56.0× RT** (`266.2k`, **`+0.04%`**) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1 kbps | 4.9× RT | 35.7× RT (`401.3k`) | **52.2× RT** (`401.3k`, **`0.00%`**) |
| tayori — 方舟 | 24b / 48k | 1,799.2 kbps | 4.0× RT | 31.1× RT (`511.1k`) | **43.9× RT** (`511.1k`, **`0.00%`**) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4 kbps | 4.7× RT | 37.8× RT (`439.0k`) | **54.7× RT** (`439.0k`, **`0.00%`**) |

*（无损对照基线为 `FlatFLAC (block 2048)` vs. 无标签 `libFLAC -8 (block 4096)`。4 首 `v1.1.1` Vulkan 精修均达到 `55.000–55.001 dB` SNR 且 100% 通过 `flac -t`，OpenCL 精修码率完全一致；传 `--no-gpu-refine` 可达 **`66.7–81.8× RT`**，码率偏差 `+0.47%–+2.05%`，解码复核不达标时自动回退 `--gpu-refine` → `--backend cpu`。）*

22 首完整私有曲库明细表（均值 **459.3 kbps** vs. 无标签 `libFLAC -8 (block 4096)` **1,403.6 kbps**，平均码率降低 **67.3%**，区间 **42.3%–78.4%**，`22/22` 通过 `flac -t`，`0` 新增削波；注：CSV 内 `auto55_rt` 列为 `v1.0.0` 基线吞吐，上表 4 首全长曲为 `v1.1.1` 实测吞吐；仓库不含私有音频）：[benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。

55 dB 下，22 首逐曲等权平均节省 **64.70%**（同为 2048 样本块长）和 **64.65%**（4096 无损基线）。67.3% 采用平均码率的比值。 [CSV](benchmarks/block_size.csv)

---

## 开放式社区 ABX 试听演示

基于 6 组公开 **EBU SQAM** 音频的开放式社区试听/盲测演示页面（Web Audio 原生解码标准 FLAC，无爆音切轨；当前样本量不构成正式统计学结论）：**https://2080tismqz.github.io/FlatFLAC/**  
分开记录辨别率（`X = A/B` 与二项检验 *p* 值）和听感偏好；提交时生成预填 GitHub Issue，由 GitHub Actions 自动校验并汇总至页面统计表。

---

## 局限说明

- **适用定位**：面向 400–600 kbps、要求标准 FLAC 生态兼容的便携/归档场景；若不需 FLAC 兼容且目标是 128–256 kbps 极小流媒体，请使用 Opus。
- **依赖 FLAC 码流特性（不适配 ALAC）**：收益依赖 FLAC 原生逐子帧 `wasted_bits` 右移机制；标准 ALAC 缺少该字段，直接做 `2^s` 格点量化反而增大 ALAC 体积（见 [ALAC 码流边界与实测](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- **采样率范围（`1.2.0`）**：原生支持 44.1/48/96 kHz 单/双声道 16/24-bit WAV/FLAC/AIFF。

---

## 从源码构建与开源协议

```sh
# Windows x64 便携包（需 Python 3.12、Rust、ziglang、libFLAC.dll、flac.exe；无需 Vulkan SDK）
python cli/windows.py

# Debian 12 amd64 .deb 包（需 gcc、rustc、python3、libflac12、flac；无需 Vulkan SDK）
sh cli/debian.sh

# 运行轻量合成音频自动化回归测试（不依赖私有音频）
python -m unittest discover -s tests -v
```

`--backend cpu` 下 Windows（`libFLAC 1.5.0`）与 Debian（`libflac12 1.4.2`）交叉解码 PCM 逐样本一致（`max_abs_diff = 0`）。  
源码基于 [Apache License 2.0](LICENSE) 开源；[docs/audio/](docs/audio/README.md) 下的 EBU Tech 3253 (SQAM) 第三方测试音频不在 Apache-2.0 授权范围内，仅作非商业评测与盲测演示（详见 [NOTICE](NOTICE)）。
