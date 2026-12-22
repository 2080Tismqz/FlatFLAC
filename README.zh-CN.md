<div align="center">

# FlatFLAC

**不改解码器，让你的标准 FLAC 体积缩小 40%–75%。**  
*纯整数数学 · 整曲定码率 / 定 SNR 控制 · 100% 标准 `.flac` 原生播放*

[English](README.md) | **简体中文** | [日本語](README.ja.md)

🎧 **[在线参与公开集 ABX 盲听测试（GitHub Pages）](https://2080tismqz.github.io/FlatFLAC/)** · 📦 **[下载 v1.0.0 发行版（Windows / Debian）](https://github.com/2080Tismqz/FlatFLAC/releases)**

</div>

---

## 这是什么？

你有没有过这种想法：手里一堆 24-bit / 16-bit 无损音乐，动辄 1500–1900 kbps 太占手机和播放器空间；但又不想换成 MP3/Opus 折腾格式兼容，也不想依赖专用播放器或外挂纠错文件——**就想它还是一个普普通通的标准 `.flac` 文件，插哪里都能直接播，同时没有心理声学染色，体积砍掉一半多？**

这就是 **FlatFLAC**（命令行工具 `flatflac`）做的事情。

在把双声道 PCM 交给标准 `libFLAC -8` 打包之前，它先把每 2,048 样本帧映射到一组干净的 $2^s$ 整数格点上（在独立 L/R 与精确整数 Mid-Side 之间离散切换），直接读取 `libFLAC` 编出来的**真实帧字节数**，再用整曲拉格朗日分配把字节花在刀刃上：安静简单的段落不浪费码率，复杂高潮段给足精度。

---

## 快速上手

直接在 [Releases](https://github.com/2080Tismqz/FlatFLAC/releases) 下载对应发行版：
- **Windows x64**：解压 `flatflac-1.0.0-win64.zip` 即可运行 `flatflac.exe`（免安装，不需要 GPU 或额外配置 Python）。
- **Debian 12 (amd64)**：`sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
# 1. 定码率模式：严格约束整曲平均码率上限（十进制 kbps）
flatflac input.flac output.flac --bitrate 440

# 2. 定 SNR 模式：保证整首歌全频平均 SNR 不低于目标值（dB），自动找最小文件
flatflac input.wav output.flac --snr 55

# 3. 自动预设模式（compact = 45 dB / balanced = 55 dB / quality = 65 dB）
flatflac input.flac output.flac --auto balanced --json
```

> **使用须知**：FlatFLAC 本质是**有损预处理 + 标准 FLAC 无损封装**，落盘前会自动跑官方 `flac -t` 校验。如果原曲无损本身就小于预算（或是静音），会自动无损回退。`v1.0.0` 首版暂不自动复制标签和封面，需要的话可用 `metaflac` 回填。

---

## 用你自己的耳朵听听看（公开集 ABX 盲听网站）

指标再好看也不如自己盲听一耳朵。我们用**公开的 EBU SQAM 测试集**（小提琴、响板、钢片琴、钢琴、英语女声、ABBA 流行混音）搭了一个纯静态在线 ABX 盲听站：

👉 **[https://2080tismqz.github.io/FlatFLAC/](https://2080tismqz.github.io/FlatFLAC/)**

- 浏览器直接用 Web Audio API 原生解码两份标准 `.flac`，A / B / X 零爆音同步瞬切（支持空格和 `1/2/3` 快捷键）。
- 严格把**“能否听出区别（X 是谁）”**和**“更喜欢哪一个”**分开记录，实时算二项检验 $p$ 值。
- 测完点一下 **通过 GitHub Issue 提交结果**，GitHub Actions 会自动校验并汇总到网页底部的社区公开统计表里。

---

## 踩坑实录：我们是怎么从神经网络一路砍成“零参数纯数学”的？

说实话，这个项目最初是从深度学习起步的——最开始我们也觉得“2026 年了，当然得上神经网络”。但一路实测下来，数据和人耳一次次把我们拉回了纯数学：

1. **第一代：Unrolled PGD 神经网络（约 10 万参数）**  
   在 4 GB 显存上训了个端到端展开网络，想让模型自己学波形扰动去压小 Rice 残差。结果折腾完一对比，反而打不过解析格点量化。
2. **第二代：Bark 心理声学 + 神经噪声整形（5,649 参数）**  
   我们试过借心理声学掩蔽模型把量化噪声往高频推，纸面 NMR 刷得非常漂亮。结果一上人耳盲听，**一耳朵就听出穿帮**——人声高音发闷、乐器下潜发糊不干脆。切频谱一查，原来是经典的 **Bode 水床效应**：为了压低人耳本来听不太清的 16–20 kHz，因果整形把 **+3.7 到 +4.9 dB** 的额外噪声反手倒进了最敏感的 20 Hz–4 kHz 核心频段！狠心把 Bark 和一切噪声整形滤波器全砍掉（纯平坦量化）之后，不仅听感一下子通透干脆了，客观指标还顺手反超了 WavPack Hybrid。
3. **第三代：轻量神经候选排序器（2,500 参数）**  
   最后我们想：那留个极小的 MLP 只用来猜候选步长、帮编码器提提速总行吧？结果拿到全新多曲风歌单上一测，它要跑的 `libFLAC` 计价遍数和两行解析公式一模一样（都是 ~11 遍），平均 SNR 还低了 `-0.007 dB`（独奏钢琴上甚至漏选掉了 `-0.44 dB`）。于是彻底从主线移除了神经网络和 PyTorch 依赖。
4. **最终版：FlatFLAC v1.0（0 参数，C + Rust）**  
   留到最后的全是硬核纯数学：C 统计内核 + Rust 整数格点（L/R + 精确整数 Mid-Side 提升）、真实 `libFLAC -8` 帧包缓存复用、整曲拉格朗日码率分配，以及后来在波里尼贝多芬《悲怆》上抓出并补上的**近无损低移位补救**（让这首钢琴 440k 档从 `51.86 dB` 直接暴涨到 **`75.25 dB`**！）。

不需要显卡、没有黑盒过拟合、纯 CPU 跑出 **20–26× 实时**，这大概是整个项目最让人踏实的反转。

---

## 核心实测与图表

### 1. 6 首未见封存母带率失真对比（vs WavPack Hybrid & lossyWAV）
严格在共同质量重叠区间做 PCHIP 积分、零外推（负值代表 FlatFLAC 更省码率）：

| 对照基线 | 0–20 kHz 带内 | 全频 SNR | SegSNR | 弱段 P10 | 极弱 P01 | 高频 LSD (4–20k) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs WavPack Hybrid** (`-h -x --use-dns`) | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs WavPack Hybrid** (`-h -x --use-dns`) | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="6 首未见封存母带 0-20 kHz 带内 SNR 率失真曲线" width="92%" />
</p>

### 2. 收益从哪来？（整曲分配 + 整数 Mid-Side 消融）
相比每 5 秒各自卡死码率，整曲统一分配能把简单段落省下的码率支援给高潮复杂段落——在一首 24-bit/48 kHz 人声曲上，同文件大小下整曲分配比局部预算多拿了 **+9.32 dB** 全频 SNR：

<p align="center">
  <img src="docs/assets/allocation.png" alt="整曲预算分配与局部预算对比" width="88%" />
</p>

整数 Mid-Side 格点在公开 SQAM 和 Hi-Res 曲目上稳定拉升 P10 与带内 SNR；功率加权指数 $\alpha = 0.8$ 在整体 SNR 和安静段落保护之间取得平衡：

<p align="center">
  <img src="docs/assets/ms.png" alt="整数 Mid-Side 消融实验" width="88%" />
</p>

<p align="center">
  <img src="docs/assets/alpha.png" alt="功率加权指数 alpha 敏感性扫描" width="88%" />
</p>

### 3. 坦诚说短板：高频 LSD 为什么落后 WavPack？
我们没有回避相对 WavPack 的 `+18%` HF LSD 差距，而是逐频点做了二维分解：净差距的 **95.84%** 落在 **12–20 kHz 且原曲本身低于 −80 dB** 的极弱频谷里——因为 FlatFLAC 的量化白噪是平坦的，在几乎没信号的极高频谷里拉高了对数比值（哪怕在部分曲目上我们的 16–20 kHz 总误差能量其实比 WavPack 还低）：

<p align="center">
  <img src="docs/assets/joint.png" alt="HF LSD 差距二维频段-电平贡献热力图" width="84%" />
</p>

---

## 私有曲库 22 首整曲 CLI 实测结果

为了验证流行、摇滚、电子、Vocaloid、交响乐与古典钢琴等真实听歌场景，我们用独立编译好的 `flatflac.exe`（`v1.0.0`）对 **22 首私有原曲**完整跑了一遍 `--bitrate 440` 与 `--auto balanced`（55 dB SNR 下限）。**所有临时编码音频读完数据后已立即删除，且本仓库不包含任何私有原曲音频**。完整 22 首明细表见 [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。

- **定码率 `--bitrate 440`**：22/22 全部通过 `flac -t`，新增满幅削波 **0 个**，中位速度 **`22.0×` 实时**（`14.5×–26.2×`）。
- **自动均衡 `--auto balanced`（55 dB）**：22/22 全部精准落在 **`55.00–55.08 dB`**，平均码率 **`459.4 kbps`**（原曲均值 `1,448 kbps`，平均省 **~68%**），从独奏钢琴的 `253 kbps` 到高密度音游曲的 `630 kbps` 自动伸缩。

| 序号 | 曲目（私有音频不入库） | 规格 | 原曲 kbps | `--bitrate 440` SNR（速度） | `--auto balanced` (55 dB) 码率 |
|---|---|---|---:|---:|---:|
| 01 | YOASOBI — 群青 | 24b / 48k | 1884 | 47.38 dB (18.7×) | **539.3 kbps** (55.02 dB) |
| 02 | milet & Aimer & 幾田りら — おもかげ | 24b / 44.1k | 1654 | 51.98 dB (23.6×) | **479.7 kbps** (55.00 dB) |
| 03 | 万能青年旅店 — 泥河 | 24b / 48k | 1789 | 50.57 dB (21.2×) | **505.6 kbps** (55.06 dB) |
| 04 | RADWIMPS — グランドエスケープ | 24b / 44.1k | 1591 | 54.25 dB (23.9×) | **448.8 kbps** (55.02 dB) |
| 05 | Eminence — 彼女と彼女の猫 (Piano) | 24b / 44.1k | 1176 | 73.81 dB (14.5×) | **252.9 kbps** (55.08 dB) |
| 07 | 25時、ナイトコードで。 — ド屑 | 16b / 44.1k | 864 | 60.36 dB (24.0×) | **385.5 kbps** (55.03 dB) |
| 09 | 米津玄師 × DAOKO — 打上花火 | 24b / 48k | 1690 | 51.90 dB (20.6×) | **481.7 kbps** (55.06 dB) |
| 13 | G.E.M. 邓紫棋 — 光年之外 | 16b / 44.1k | 1447 | 56.51 dB (24.2×) | **423.2 kbps** (55.03 dB) |
| 18 | 初音ミク — 初音ミクの消失 | 16b / 44.1k | 1016 | 49.43 dB (24.8×) | **514.4 kbps** (55.02 dB) |
| 19 | sasakure.UK — the EmpErroR | 24b / 48k | 1900 | 41.65 dB (22.2×) | **630.4 kbps** (55.00 dB) |
| 21 | Eminence — 想い出は遠くの日々 (交响) | 24b / 44.1k | 1173 | 73.23 dB (21.6×) | **257.1 kbps** (55.02 dB) |
| 22 | Maurizio Pollini — 贝多芬《悲怆》第一乐章 | 16b / 44.1k | 505 | **75.25 dB** (24.1×, 近无损补救) | **266.1 kbps** (55.00 dB) |

*（全部 22 首完整数据见 [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。）*

---

## 坦诚列出当前局限

- **不是为了在 128–256 kbps 替代 Opus**：如果你不要求标准 FLAC 兼容、只求极限小体积流媒体，请直接用 Opus。FlatFLAC 的定位是 **400–600 kbps 档位、标准 FLAC 生态内的高波形保真（45–80 dB SNR、无心理声学失真、无 48 kHz 强制重采样）**。
- **`v1.0.0` 支持范围**：仅支持双声道 16/24-bit、44.1/48 kHz 的 WAV/FLAC（单声道与 96 kHz 会直接拒绝并给出提示）。
- **暂不搬运元数据**：`v1.0.0` 专注纯音频流，封面与标签需另行用 `metaflac` 写入。

---

## 从源码构建与开源协议

Windows 便携包构建脚本见 `cli/windows.py`，Debian `.deb` 构建脚本见 `cli/debian.sh`。  
项目源码采用 [MIT License](LICENSE) 开源；在线 ABX 盲听音频来自公开的 EBU SQAM 测试素材。
