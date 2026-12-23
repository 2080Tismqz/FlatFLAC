# FlatFLAC

[English](README.md) | **简体中文** | [日本語](README.ja.md)

面向标准 `libFLAC -8` 的确定性、零权重整数率失真（RDO）预处理器。  
在保持 **100% 标准 `.flac` 原生解码兼容**的前提下，相对无标签 `libFLAC -8` 缩小立体声 16/24-bit 文件体积 **42%–78%**（22 首曲目 55 dB SNR 均值缩小 **67.3%**），支持整曲定码率或定 SNR 控制，CPU 吞吐中位数 **22.0× 实时**（`14.5–26.2×`）。

- **发行版下载（Win64 ZIP / Debian 12 `.deb`）**：https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0
- **在线公开集 ABX 盲测（EBU SQAM）**：https://2080tismqz.github.io/FlatFLAC/
- **设计笔记与神经负结果记录**：[docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## 快速上手与 CLI 契约

从 [Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0) 获取预编译发行版：
- **Windows x64**：解压 `flatflac-1.0.0-win64.zip` 直接运行 `flatflac.exe`（独立运行，无需 Python/GPU）。
- **Debian 12 (amd64)**：`sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
flatflac input.flac output.flac --bitrate 440
flatflac input.wav  output.flac --snr 55
flatflac input.flac output.flac --auto balanced --json
```

| 参数 | 含义与单位 | 范围 / 预设 | 回退与退出行为 |
|---|---|---|---|
| `--bitrate` | 整曲平均码率上限，十进制 kbps（含 FLAC 容器封装：`bytes <= round(kbps * 125 * frames / sr)`） | `> 0`（与 `--snr`/`--auto` 互斥） | 无损在预算内则优先无损；不可行时退出码 `3` 且不写文件 |
| `--snr` | 整曲双声道全频 SNR 下限，单位 dB（基于最终解码流 `float64` 分块实算） | `> 0` | 在达标解中选最小文件；精确无损/静音上报 `exact=true, snr_db=null` |
| `--auto` | 复用 `--snr` 控制器的标定预设 | `compact` (45 dB)、`balanced` (55 dB)、`quality` (65 dB) | 输出与等价 `--snr` 一致；自动无损回退 |
| `--json` | 向 `stdout` 输出结构化 JSON 报告（人类日志走 `stderr`） | 开关（`--workers 1..4` 默认 `3`；可选 `--trace`） | 退出码：`0` 成功、`2` 参数/格式/路径错误、`3` 预算不可行、`4` I/O 或校验失败 |

**输入输出边界（Contract）：** 仅接受非空双声道 16/24-bit、44.1/48 kHz 的 PCM WAV/FLAC（单声道、96 kHz、目标已存在或输入输出同路径均退出 `2`）。输出先写同目录临时文件，经 `flac -s -t` 校验通过后原子提交；无损已达标或数字静音自动无损回退。`v1.0.0` 暂不复制 Vorbis 标签、seek table 与封面图。

---

## 算法流程

1. **整数格点量化（C + Rust，0 参数）**：将每 2,048 样本帧映射至 `2^s` 整数格点，逐帧在独立 L/R 与精确整数 Mid-Side 提升间离散切换（溢出时自动回退 L/R），不做心理声学噪声整形或因果反馈滤波。
2. **真实 `libFLAC -8` 字节计价**：使用标准 `libFLAC -8` 实测候选帧字节数，并在多次预算探测间按 `(frame_index, shift)` 缓存复用帧包。
3. **整曲拉格朗日分配（α = 0.8）**：在整曲维度求解统一率失真预算，将安静简单段落省下的字节分配给高密度复杂段落。
4. **近无损低移位补救**：当宽动态音频（如独奏钢琴）导致候选窗口在零移位端退化时，追加一次低移位（`k = 2`）探测，仅在总字节不超限且全局 MSE 与 P01 尾段 SNR 均改善时采纳。

*（Mid-Side 与 α 消融、FSLAC 对比以及三代神经网络被淘汰的完整实证见 [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)。）*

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

### 3. 22 首私有曲库 CLI 汇总（相对无标签 `libFLAC -8`）
使用独立 `flatflac.exe`（`v1.0.0`）实测 22 首私有原曲（临时编码文件读数后立即删除，本仓库不含任何私有音频；完整 22 首明细见 [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)）：
- **`--bitrate 440`**：`22/22` 通过 `flac -t`，新增满幅削波 `0`，吞吐中位数 **22.0× 实时**（`14.5–26.2×`，CPU）。
- **`--auto balanced` (55 dB)**：`22/22` 落在 `55.00–55.08 dB`，均值 **459.3 kbps** vs. 无标签 `libFLAC -8`（block 4096）均值 **1,403.6 kbps** —— 均值缩小 **67.3%**（中位 **70.8%**，单曲区间 **42.3%–78.4%**）。

| 代表曲目（私有音频不入库） | 规格 | 无标签 `FLAC -8` | `--bitrate 440` SNR（速度） | `--auto balanced` (55 dB) |
|---|---|---:|---:|---:|
| Maurizio Pollini — 贝多芬《悲怆》第一乐章（钢琴） | 16b / 44.1k | 461.1 kbps | **75.25 dB** (24.1×, rescue) | **266.1 kbps** (−42.3%, 55.00 dB) |
| YOASOBI — 群青（流行） | 24b / 48k | 1,859.3 kbps | 47.38 dB (18.7×) | **539.3 kbps** (−71.0%, 55.02 dB) |
| sasakure.UK — the EmpErroR（高密度 EDM） | 24b / 48k | 1,884.8 kbps | 41.65 dB (22.2×) | **630.4 kbps** (−66.6%, 55.00 dB) |

---

## 公开集 ABX 盲测

基于 6 组公开 **EBU SQAM** 音频的静态浏览器 ABX 测试站（Web Audio 原生解码标准 FLAC，无爆音切轨）：**https://2080tismqz.github.io/FlatFLAC/**  
分开记录辨别率（`X = A/B` 与二项检验 *p* 值）和听感偏好；提交时生成带 `abx-result` 标签的 GitHub Issue，由 GitHub Actions 自动校验并汇总至页面统计表。

---

## 局限说明

- **适用定位**：面向 400–600 kbps、要求标准 FLAC 生态兼容的便携/归档场景；若不需 FLAC 兼容且目标是 128–256 kbps 极小流媒体，请使用 Opus。
- **依赖 FLAC 码流特性（不适配 ALAC）**：收益依赖 FLAC 原生逐子帧 `wasted_bits` 右移机制；标准 ALAC 缺少该字段，直接做 `2^s` 格点量化反而增大 ALAC 体积（见 [ALAC 码流边界与实测](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- **格式与元数据（`v1.0.0`）**：仅支持 44.1/48 kHz 立体声 16/24-bit WAV/FLAC；标签与封面需另行通过 `metaflac` 回填。

---

## 从源码构建与开源协议

```sh
# Windows x64 便携包（需 Python 3.12、Rust 工具链、ziglang、libFLAC.dll、flac.exe）
python cli/windows.py

# Debian 12 amd64 .deb 包（需 gcc、rustc、python3、libflac12、flac）
sh cli/debian.sh
```

Windows（`libFLAC 1.5.0`）与 Debian（`libflac12 1.4.2`）交叉解码 PCM 逐样本一致（`max_abs_diff = 0`）。  
源码基于 [Apache License 2.0](LICENSE) 开源；公开 ABX 音频来自 EBU SQAM 测试素材。
