<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <a href="README.md">English</a> | <strong>简体中文</strong> | <a href="README.ja.md">日本語</a><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.0"><strong>v1.4.0 纯 C11 原生 CLI + 独立桌面 GUI</strong></a> · Windows x64 / Linux x86_64 · <a href="cli/GUI.md">GUI.md</a>
</p>

<br clear="left"/>

FlatFLAC 先对 PCM 做有损量化，再用标准 FLAC 编码，普通 FLAC 播放器即可播放。**请保留原始音源。**

1.4.0 在立体声和差量化时保留中声道的半个 LSB 精度，并按最终编码帧核对字节预算。即使启用 GPU 粗筛，原生 CLI 也需要 AVX2、FMA3 和 BMI2。

![FlatFLAC 1.4.0 GUI](docs/gui-zh.png)

- **定位文件**　双击队列中的歌曲打开源文件夹，Windows 会选中对应文件。“打开输出”进入导出目录。
- **查看体积**　列表逐首显示压缩前后的体积，任务结束后显示合计。悬停在体积上可查看精确字节数，悬停在码率上可查看核心流预算、余量及末步修正。
- **选择加速器**　自动模式下设备框只读，切换到“显卡 GPU”后可选 Vulkan 或 OpenCL，再按名称选卡。并行曲目共享 CPU 总线程数。
- **管理队列**　勾选用于批量移除，所有留在列表中的曲目都会处理。“恢复默认”将输出目录设回 `flatflac_output`。遇到同名文件时，弹窗列出自动编号后的名称供确认。

- **发行版下载（Win64 独立便携版 / Win64 纯 CLI / Linux `.deb` & `.tar.gz`）**：https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.0
- **在线公开集 ABX 盲测（EBU SQAM，已同步 v1.3.0 样本）**：https://2080tismqz.github.io/FlatFLAC/
- **CLI 与架构规格书（`v1.4`）**：[docs/CLI_SPEC_v1.4.md](docs/CLI_SPEC_v1.4.md) · **设计笔记与消融**：[docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## 快速上手

按平台任选一个包。已发布的版本见 [GitHub Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.0)。
- **Windows x64（独立便携全功能版）** · `flatflac-1.4.0-win64-standalone.zip`（约 22.9 MiB）— 内置精简运行时，**无需预装 Python 或 Qt**；解压后双击 `FlatFLAC-GUI.exe`，命令行使用 `flatflac.exe`。
- **Windows x64（纯命令行极简版）** · `flatflac-1.4.0-win64-cli.zip`（约 0.4 MB）— 仅含原生 C11 `flatflac.exe` + `libFLAC.dll`。
- **Debian / Ubuntu（桌面全功能版）** · `sudo apt install ./flatflac-desktop_1.4.0-1_amd64.deb` — 安装 `/usr/bin/flatflac`、`/usr/bin/flatflac-gui`、应用图标与桌面快捷方式（`libvulkan1` 与 `ocl-icd-libopencl1` 仍在 `Suggests:`）。
- **Debian / Ubuntu（无头服务器纯 CLI 版）** · `sudo apt install ./flatflac_1.4.0-1_amd64.deb` — 零 X11/Qt/Vulkan 强依赖。
- **通用 Linux（x86_64，glibc 2.28+）** · `flatflac-1.4.0-linux-amd64.tar.gz` — 免编译便携包。

```sh
# 单文件处理（默认多块长 DAG，自动搬运标签、ReplayGain、封面并重建 SEEKTABLE）
flatflac input.flac -o output.flac --auto balanced --verify

# 兼容模式（严格固定 2048 块长 blocking_strategy=0，适配老旧车机与硬件播放器）
flatflac input.flac -o output.flac --auto balanced --compat --verify

# 目录递归批处理 + GPU 常驻上下文 + 并发与安全防呆
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# 挂接 FFmpeg 标准流管道（内部自动缓冲整轨再做全局 RDO）
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# 独立多线程 AVX2+FMA3 失真与合规质检（核心计算仅 ~9–15 ms）
flatflac output.flac --analyze input.flac --json
```

| 参数 | 含义与单位 | 范围 / 预设 | 回退与退出行为 |
|---|---|---|---|
| `--auto` / `--snr` | 整曲未加权信噪比目标 | compact 50 / balanced 55 / quality 60 dB | 同时指定 `--max-bitrate` 时码率上限优先 |
| `--bitrate` | 整曲平均音频码率上限（十进制 kbps） | `> 32`（与 `--snr`/`--auto` 互斥） | 无损在预算内优先无损；不可行退出 `3` |
| `--compat` | 固定 2048 采样点 | `blocking_strategy=0` | 适用于不支持变长帧的旧设备及部分 Android 播放器 |
| `--backend` | 计算后端（`--device <idx>`、`--list-devices`） | `auto`（默认）、`cpu`、`vulkan`、`opencl` | `auto` 短曲 `< 15 s` 走 CPU，长曲自动按 Vulkan → OpenCL → CPU 探测；运行时动态加载动态库 |
| `--verify` / `--analyze` | 进程内 `libFLAC` CRC+MD5 解码 + 最多 最多 8 线程 AVX2 审计 | 核验 SNR、SegSNR、P10、P01、Worst512、削波与 $T_{ijh}$ 单样本硬界 | MD5/CRC 失败、新增削波或 $T_{ijh}$ 违例退出 `3` |
| 批处理与脚本 | `-r`、`-j N`、`-w N`、`--skip-existing`、`--keep-smaller`、`--in-place`、`--no-metadata`、`--no-encoder-tag`、`--force`、`--dry-run`、`--json` | `stdout` 仅输出音频（`-o -`）或 JSON/NDJSON；日志走 `stderr` | 退出码：`0` 成功、`2` 参数/格式/防二次压缩拦截、`3` 编码或校验失败、`4` I/O 或信号中断、`5` 批量部分失败 |

**码率口径**　上限覆盖 42 字节的文件标识、STREAMINFO 及其块头，再加所有音频帧。标签、封面和定位表另计。可用 `--json` 核对 `core_bytes` 和 `budget_bytes`。

GUI 自定义 SNR 下限 30.79 dB 是估算值，实际可达值取决于信号。受限码率下，`repair_excess_bytes` 记录末步修正前超出的字节数。替换帧的收益只计算到补足当前缺口为止。`orig_bytes` 和 `out_bytes` 均计入元数据。

**输入输出边界（Contract）：** 原生支持 44.1 / 48 / 96 kHz 的 16/24-bit 单声道/立体声 FLAC、WAV、AIFF（非支持格式退出 `2` 并打印可复制的 `ffmpeg` 管道转码命令；完整 FLAC 流末尾附带第三方 ID3v1/APEv2 尾部标签字节可安全兼容）。采用 `<name>.flac.flatflac.tmp` 原子替换、`SIGINT`/`SIGTERM` 自动清理残余文件；默认搬运元数据/封面并写 `ENCODER`/`ENCODER_ORIG`；自动拦截已处理的 FlatFLAC/lossyWAV 二次压缩（16-in-24 / 20-in-24 常量零填充无损盘不误报，需 `--force` 放行）。

---

## 1.4.0 编码流程

1. 整曲共享一个预算。用 `--backend cpu --equal-screen` 启用较宽的候选搜索，候选半径从默认 ±1 扩至 ±3。
2. Vulkan 合并调度，OpenCL 分组归约 LPC 自相关项。两者负责粗筛，后续 AVX2 精修在线程内复用缓冲区。
3. 奇数档位上即使左右之和为奇数，也保留精确中点。写出前用最终帧长核对预算。

*（详见 [docs/CLI_SPEC_v1.4.md](docs/CLI_SPEC_v1.4.md) 与 [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)。）*

---

## 基准实测 · 以下为 v1.3.0 历史数据

*以下全部为客观指标数据，暂不做听感透明结论。*

### 1. 6 首未见封存母带 vs. WavPack Hybrid、lossyWAV 与 FlatFLAC v1.1/v1.2
4×24-bit + 2×16-bit（44.1/48 kHz），严格在共同质量重叠区间做 PCHIP BD-Rate 积分、零外推（负值表示 FlatFLAC v1.3.0 码率更低；[CSV](benchmarks/bd_summary_v130.csv)）：

| 对照基线（v1.3.0 vs. 对手） | 0–20 kHz 带内 | 全频 SNR | SegSNR | 弱段 P10 | 极弱 P01 | 高频 LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−17.74%** | **−17.13%** | **−4.65%** | **−19.12%** | **−18.64%** | +16.97% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.43%** | **−15.92%** | **−3.74%** | **−17.41%** | **−20.20%** | +15.73% |
| **24-bit vs. lossyWAV + FLAC -8** | **−31.11%** | **−30.27%** | **−17.23%** | **−32.85%** | **−34.26%** | +3.58% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.64%** | **−30.09%** | **−6.90%** | **−32.75%** | **−33.37%** | +5.55% |
| **24-bit vs. FlatFLAC v1.1/v1.2**（固定 2048） | **−1.02%** *(4/4)* | **−1.14%** *(4/4)* | **−1.08%** *(4/4)* | **−1.18%** *(4/4)* | **−1.30%** *(4/4)* | **−1.31%** *(4/4)* |
| **16-bit vs. FlatFLAC v1.1/v1.2**（固定 2048） | **−0.79%** *(2/2)* | **−0.83%** *(2/2)* | **−0.77%** *(2/2)* | **−0.75%** *(2/2)* | **−0.90%** *(2/2)* | **−1.20%** *(2/2)* |

- **固定块兼容模式（`--compat`）**：仍小幅优于 FlatFLAC v1.1/v1.2（带内/SNR/SegSNR/P10/HF LSD 改善 `−0.16% ~ −0.45%`），相对 WavPack 带内 BD-Rate 达 **−16.98% / −15.86%**，实测速度达 **`75–94× RT`**。
- **HF LSD 偏高原因（`+15.73%` / `+16.97%`）**：**并非**高频滚降或低通切频。HF LSD 是对数比值误差指标（越低越好），对近乎静音的频段与大音量主频段赋予相近权重；相对 WavPack 的净差距中有 **96.69%** 来自 **12–20 kHz 且低于 −80 dB 的微弱谷值**，系平坦量化底噪拉高了对数比值（在公开 24-bit/96 kHz 子集上，相对 WavPack 的 HF LSD 反转为 **−7.29%**；[分解图](docs/assets/joint.png)）。高频听感可直接通过 [Open ABX 盲测](https://2080tismqz.github.io/FlatFLAC/) 验证。

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="6 首未见封存母带 0-20 kHz 带内 SNR 率失真曲线（v1.3.0 vs v1.1/v1.2、WavPack、lossyWAV）" width="92%" />
</p>

<p align="center">
  <img src="docs/assets/v130_upgrade.png" alt="FlatFLAC v1.3.0 相对 v1.1/v1.2 压缩率提升与吞吐演进" width="92%" />
</p>

### 2. 整曲分配 vs. 局部分块预算
在 24-bit/48 kHz 人声曲 440 kbps 下，**FlatFLAC v1.3.0** 整曲全频 SNR 达 **53.67 dB**（相比 `v1.1` 整曲 `52.59 dB` 再升 **+1.08 dB**，相比 5.46 秒分块预算 `43.76 dB` 提升 **+9.91 dB**，相比早期分块基线 `43.27 dB` 提升 **+10.40 dB**）：

<p align="center">
  <img src="docs/assets/allocation.png" alt="整曲 v1.3.0 与 v1.1 及 5.46 秒分块预算对比" width="88%" />
</p>

### 3. 吞吐与私有曲库实测（`--snr 55`，纯 C11 CPU vs. Quadro P2000 GPU）
4 首完整曲目（共 23 分钟，16/24-bit，`0` 削波、`0` $T_{ijh}$ 违例、100% 通过 `flac -t`；[CSV](benchmarks/throughput4_v130.csv)）：

| 曲目（`--snr 55`，私有音频不入库） | 规格 | 无标签 `FLAC -8` (`4096`) | v1.1.1 Vulkan | **v1.3.0 C11 CPU** | **v1.3.0 Vulkan** | **v1.3.0 Compat-VK**（固定 2048） |
|---|---|---:|---:|---:|---:|---:|
| 贝多芬《悲怆》第一乐章 | 16b / 44.1k | 461.1k | 56.0× (`266.2k`) | 33.3× (`256.4k`) | **39.8× (`256.3k`)** | **45.1× (`261.0k`)** |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 52.2× (`401.3k`) | 52.4× (`396.5k`) | **54.4× (`396.5k`)** | **95.4× (`400.0k`)** |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 43.9× (`511.1k`) | 41.4× (`506.6k`) | **47.7× (`506.2k`)** | **77.4× (`510.8k`)** |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 54.7× (`439.0k`) | 48.2× (`436.1k`) | **47.1× (`435.8k`)** | **91.1× (`438.4k`)** |

- **多线程 AVX2+FMA3 极速质检（`--analyze` / `--verify`）**：202 秒 24-bit/48 kHz 全曲失真/削波/$T_{ijh}$ 逐样本核验核心计算仅 **9–15 ms**（`>13,000× RT`），连同进程内 `libFLAC` CRC/MD5 解码全程约 0.3–0.4 秒。
- **22 首私有曲库汇总（`--auto balanced`，55 dB SNR）**：均值 **454.2 kbps** vs. 无标签 `libFLAC -8 (block 4096)` **1,403.6 kbps** = **−67.6%**（区间 **44.4%–79.1%**；22/22 全部小于 v1.1，22/22 通过 `flac -t`，`0` 新增削波，`0` $T_{ijh}$ 违例；中位速度 **`44.9× RT`** / 440k 档 **`47.1× RT`**；仓库不含私有音频）：[benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。
- 55 dB 下 22 首逐曲等权平均节省 **65.09%**（对比 `4096` 无损基线）和 **65.15%**（对比同 `2048` 无损基线）；67.6% 为平均码率比值：[benchmarks/block_size.csv](benchmarks/block_size.csv)。

---

## 开放式社区 ABX 试听演示

基于 6 组公开 **EBU SQAM** 音频（已更新为 **FlatFLAC v1.3.0** `--auto balanced` 输出，Web Audio 原生解码标准 FLAC，无爆音切轨；当前样本量不构成正式统计学结论）：**https://2080tismqz.github.io/FlatFLAC/**  
分开记录辨别率（`X = A/B` 与二项检验 *p* 值）和听感偏好；提交时生成预填 GitHub Issue，由 GitHub Actions 自动校验并汇总至页面统计表。

---

## 局限说明

- **适用定位**：面向 400–600 kbps、要求标准 FLAC 生态兼容的便携/归档场景；若不需 FLAC 兼容且目标是 128–256 kbps 极小流媒体，请使用 Opus。
- **依赖 FLAC 码流特性（不适配 ALAC）**：收益依赖 FLAC 原生逐子帧 `wasted_bits` 右移机制；标准 ALAC 缺少该字段，直接做 `2^s` 格点量化反而增大 ALAC 体积（见 [ALAC 码流边界与实测](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- **指令集与采样率（`v1.4.0`）**：预编译 x86_64 发行版面向 `x86-64-v3`（AVX2+FMA3+BMI2），原生支持 44.1 / 48 / 96 kHz 单/双声道 16/24-bit WAV、FLAC、AIFF。

---

## 从源码构建与开源协议

```sh
# Linux x86_64 原生源码编译（需 gcc/clang，运行时需 libflac12/14，无需 Vulkan/OpenCL SDK）
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 交叉编译与一键打包（需 Python 3.12、ziglang、PyQt6、PyInstaller）
# FLATFLAC_DLL = x64 libFLAC.dll 的完整路径
python src/native/build_all.py

# 原生 C11 CLI 回归测试
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
```

源码基于 [Apache License 2.0](LICENSE) 开源；[docs/audio/](docs/audio/README.md) 下的 EBU Tech 3253 (SQAM) 第三方测试音频不在 Apache-2.0 授权范围内，仅作非商业评测与盲测演示（详见 [NOTICE](NOTICE)）。
