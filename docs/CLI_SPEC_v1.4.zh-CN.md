# FlatFLAC 1.4.1 原生 CLI 使用指南与规格

[English](CLI_SPEC_v1.4.md) | **简体中文**

`flatflac` 是纯 C11 编写的 FLAC（RFC 9639）有损预处理命令行工具，默认生成体积更小的标准 FLAC 文件，也支持通过 `--dualstream` 生成可逐样本无损还原的 `.flatflacc` 副流。

---

## 1. 命令总览

```sh
# 1) 单文件压缩（默认 --auto balanced，55 dB）
flatflac <input> -o <output.flac> [options]

# 2) 目录批量压缩（递归保持目录结构，支持并发）
flatflac <in_dir> -o <out_dir> -r [-j N] [-w M] [options]

# 3) 标准输入/输出管道（整曲缓冲后执行全局分配）
ffmpeg -i in.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - -o out.flac [options]
flatflac input.wav -o - [options] > out.flac

# 4) DualStream 双流生成、校验与无损还原
flatflac <input> -o <song.flac> --dualstream [options]
flatflac --verify-pair <song.flac> [--correction <song.flatflacc>] [--json]
flatflac --restore <song.flac> [--correction <song.flatflacc>] -o <out.flac|out.wav> [-f] [--json]

# 5) 独立失真与合规质检（AVX2+FMA3）
flatflac <encoded.flac> --analyze <reference.flac> [--json]

# 6) 查询本机 CPU / Vulkan / OpenCL 设备
flatflac --list-devices
```

原生支持格式：44.1 / 48 / 96 kHz、16 / 24-bit、单声道 / 立体声的 FLAC、WAV、AIFF。其他格式（M4A、ALAC、APE、WV、DSD 等）通过 FFmpeg 管道输入。

---

## 2. 完整 CLI 指令参数表

### 2.1 质量与码率控制（`--auto`、`--snr`、`--bitrate` 三者互斥）

| 参数 | 取值 / 默认值 | 说明 |
|---|---|---|
| `--auto <preset>` | `compact` / `balanced` / `quality`（默认 `balanced`） | 整曲 SNR 预设：`compact` = 50 dB，`balanced` = 55 dB，`quality` = 60 dB |
| `--snr <dB>` | `(10, 130]` | 自定义整曲 SNR 下限（按双声道总信号能量与总误差能量计算；实际结果可略高于目标） |
| `--bitrate <kbps>` | `(32, 10000]` | 核心音频流平均码率上限（十进制 kbps，覆盖 42 字节头 + 全部 FLAC 帧，不含标签/封面/SEEKTABLE） |
| `--max-bitrate <kbps>` | `(32, 10000]` | 搭配 `--auto` 或 `--snr` 使用的封顶码率；超限时码率上限优先，不返工 |
| `--compat` | 关闭（别名 `--fixed-blocksize`） | 固定 2048 采样点帧（`blocking_strategy=0`），适配拒绝变长帧的老旧车机、便携播放器或部分 Android 播放器 |
| `--equal-screen` | 关闭 | 将候选搜索半径从默认 `±1` 放宽至 `±3` 并区分奇偶档位（配合 `--backend cpu` 用于受控对照实验） |
| `--no-joint` / `--no-cd` | 关闭 | 调试/消融开关：禁用多窗切趾 / 禁用 LPC 域坐标下降 |

### 2.2 硬件加速与线程调度

| 参数 | 取值 / 默认值 | 说明 |
|---|---|---|
| `--backend <mode>` | `auto` / `cpu` / `vulkan` / `opencl`（默认 `auto`） | `auto` 在 `< 15 s` 音频上走 CPU，长于 15 秒依次探测 Vulkan -> OpenCL -> CPU |
| `--device <idx>` | 整数（默认 `0`） | 指定 Vulkan / OpenCL GPU 设备索引（索引由 `--list-devices` 给出） |
| `--list-devices` | — | 以 JSON 输出检测到的 CPU、Vulkan、OpenCL 设备列表并退出 |
| `-w, --workers <N>` | `1..32`（默认 `min(CPU核数, 8)`） | 全队列共享的 CPU 工作线程总预算 |
| `-j, --jobs <N>` | `1..32`（默认 `1`） | 目录批处理并发文件数，实际并发受 `-w` 与输入文件数限制，每文件线程数按 `floor(workers / jobs)` 分配 |

### 2.3 DualStream 可逆双流（`.flatflacc`，默认关闭）

| 参数 | 取值 / 默认值 | 说明 |
|---|---|---|
| `--dualstream` | 关闭 | 在不改动主 `.flac` 任意字节的前提下，额外输出同名 `.flatflacc` 校正副流；禁止与 `--in-place` 或 `-o -` 混用 |
| `--correction <path>` | `<主文件名>.flatflacc` | 显式指定 `.flatflacc` 路径（目录批处理模式下不可设为单文件路径） |
| `--verify-pair <main>` | 主 `.flac` 路径 | 核对 `.flac` + `.flatflacc` 的头/载荷 CRC-32、SHA-256、RFC 1321 MD5 及重建范围；仅改主文件标签不影响通过 |
| `--restore <main>` | 主 `.flac` 路径（需配合 `-o`） | 通过全部哈希核对后无损还原为标准 `.flac`（继承标签/封面/CUESHEET 并重建 SEEKTABLE）或 `.wav`（按 `-o` 后缀自动选择） |

### 2.4 批处理、文件安全与质检

| 参数 | 取值 / 默认值 | 说明 |
|---|---|---|
| `-o, --output <path>` | 必填（除非 `--in-place` / `--dry-run`） | 输出文件、输出目录，或 `-`（标准输出） |
| `-r, --recursive` | 关闭 | 递归遍历输入目录并在输出目录保持原相对层级（自动忽略 `.flatflacc`） |
| `--in-place` | 关闭 | 原子替换源文件（不可与 `--dualstream` 混用） |
| `--skip-existing` | 关闭 | 目标文件已存在时跳过（退出码 `0`）；双流模式下任一目标（`.flac` 或 `.flatflacc`）存在即跳过 |
| `--keep-smaller` | 关闭 | 源为 FLAC 且成品未更小时，原样拷贝无损源文件（双流模式下同步写入合法全零残差 `.flatflacc`） |
| `--verify` | 关闭 | 写盘前进程内 `libFLAC` CRC+MD5 解码 + 多线程 AVX2 失真/削波/$T_{ijh}$ 审计 |
| `--analyze <ref>` | 无损参考路径 | 独立多线程 AVX2+FMA3 审计 `<input>` 与 `<ref>` 的 SNR、P01/P10、SegSNR、削波与误差上界 |
| `--dry-run` | 关闭 | 仅校验输入格式与参数，不执行编码与写盘 |
| `-f, --force` | 关闭 | 可覆盖单文件或还原输出，并绕过防二次压缩拦截。双流编码始终校验主流，不允许替换任一已有文件 |
| `--no-metadata` | 关闭 | 不复制 `VORBIS_COMMENT`、`PICTURE`、`CUESHEET`、`APPLICATION` 元数据块 |
| `--no-encoder-tag` | 关闭 | 不写入 `ENCODER` 标签（默认写入并把旧值保存为 `ENCODER_ORIG`） |

### 2.5 日志、诊断与库路径

| 参数 | 说明 |
|---|---|
| `--json` | 向 `stdout` 输出 JSON（目录批处理输出每行一条 NDJSON），普通日志均走 `stderr` |
| `-q, --quiet` | 静默非错误输出 |
| `--no-progress` | 关闭进度输出 |
| `--libflac <path>` | 显式指定 `libFLAC.dll` / `libFLAC.so` 路径 |
| `--version` / `-h, --help` | 打印版本信息或帮助并退出 |

---

## 3. 常用使用例

### 3.1 单文件压缩与质量档位
```sh
# 默认 55 dB 平衡档 + 编码后全量校验
flatflac song.flac -o song_55db.flac --auto balanced --verify

# 60 dB 高保真档，且硬封顶 520 kbps（不超预算）
flatflac song.flac -o song_q.flac --auto quality --max-bitrate 520 --verify

# 固定核心码率上限 440 kbps
flatflac song.wav -o song_440k.flac --bitrate 440 --verify --json

# 老旧车机 / 硬件播放器兼容模式（固定 2048 块长，blocking_strategy=0）
flatflac song.flac -o song_compat.flac --auto balanced --compat --verify
```

### 3.2 目录批量处理与并发控制
```sh
# 递归压缩整个曲库：4 路并行、总计 8 线程（每曲分 2 线程）、跳过已存在、未变小则留原曲
flatflac ./Music_Lossless -o ./Music_Compact -r -j 4 -w 8 \
  --auto balanced --skip-existing --keep-smaller --verify

# 批处理输出 NDJSON 便于脚本汇总统计
flatflac ./Album -o ./Album_Out -r -j 2 -w 8 --snr 55 --json > report.ndjson
```

### 3.3 硬件设备选择（CPU / Vulkan / OpenCL）
```sh
# 查看检测到的显卡编号
flatflac --list-devices

# 强制使用第 0 号 Vulkan 显卡
flatflac song.flac -o out.flac --backend vulkan --device 0 --snr 55

# 强制使用纯 CPU AVX2（科研或严格复现可再加 --equal-screen）
flatflac song.flac -o out.flac --backend cpu -w 8 --snr 55
```

### 3.4 FFmpeg 管道转码（处理 ALAC / M4A / APE / WavPack 等格式）
```sh
# 将 Apple Lossless (.m4a) 经管道交给 FlatFLAC 全局分配后输出标准 FLAC
ffmpeg -i master.m4a -c:a flac -ar 48000 -ac 2 -f flac - | \
  flatflac - -o master_flat.flac --auto balanced --max-bitrate 520 --verify
```

### 3.5 DualStream 可逆双流（生成、核验与还原）
```sh
# 1) 生成标准主 .flac + 可逆副流 .flatflacc（不覆盖已有配对）
flatflac master.flac -o archive/song.flac --auto balanced --dualstream --verify

# 2) 校验配对完整性（自动查找同目录 song.flatflacc，核对 CRC-32 + SHA-256 + MD5）
flatflac --verify-pair archive/song.flac --json

# 3) 显式指定副流路径校验
flatflac --verify-pair archive/song.flac --correction backup/song.flatflacc

# 4) 无损还原为标准 FLAC（自动继承主文件标签/封面/CUESHEET 并重建 SEEKTABLE）
flatflac --restore archive/song.flac -o restored/song_lossless.flac

# 5) 无损还原为未压缩 RIFF/WAVE WAV
flatflac --restore archive/song.flac -o restored/song_lossless.wav

# 6) 为新配对另选文件名，可显式覆盖还原目标
flatflac master.flac -o archive/song-2.flac --dualstream
flatflac --restore archive/song.flac -o restored/song_lossless.flac -f

# 7) 目录批量生成双流（递归自动跳过已有的 .flatflacc）
flatflac ./Masters -o ./DualArchive -r -j 2 -w 8 --auto balanced --dualstream
```

### 3.6 独立质检与二次校验
```sh
# 毫秒级 AVX2 失真、削波、T_ijh 边界与压缩率对比
flatflac out.flac --analyze master.flac --json

# 配合官方 flac 校验码流语法与 MD5
flac -t out.flac
```

---

## 4. 退出码与 JSON 字段

### 退出码
| 退出码 | 含义 |
|---:|---|
| `0` | 全部成功（含 `--skip-existing` 跳过或 `--dry-run` 正常完成） |
| `2` | 参数错误、不支持的输入格式、目标已存在未加 `-f`、或触发防二次压缩拦截 |
| `3` | 编码失败、码率约束不可行、`--verify` / `--verify-pair` / `--restore` 核验失败 |
| `4` | 文件读写错误、`libFLAC` 加载失败或收到中断信号 |
| `5` | 目录批处理部分成功、部分失败 |

### 关键 JSON 字段（`--json`）
- **编码输出**：`status`, `input`, `output`, `mode`, `backend`, `sample_rate`, `bits`, `channels`, `duration_s`, `orig_bytes`, `out_bytes`, `core_bytes`, `budget_bytes`, `repair_excess_bytes`, `out_kbps`, `savings_pct`, `is_lossless`, `kept_original`, `capped_max_bitrate`, `compat_fixed`, `workers`, `encode_rt`, `total_rt`。
- **开启 `--verify` 追加**：`verified`, `md5_ok`, `snr_db`, `seg_snr_db`, `p01_db`, `p10_db`, `worst512_db`, `weighted_d`, `new_clips`, `t_viol_samples`, `verify_ms`, `audit_ms`。
- **开启 `--dualstream` 追加**：`dualstream`, `correction`, `corr_bytes`, `pair_bytes`, `pair_verified`, `is_zero_residual`, `max_abs_err`, `base_pcm_id`, `orig_pcm_id`, `base_pcm_md5`, `orig_pcm_md5`。
- **`--verify-pair` / `--restore`**：返回 `mode`, `main`, `correction`, `base_match`, `base_md5_match`, `orig_match`, `orig_md5_match`, `base_pcm_id`, `orig_pcm_id`, `base_pcm_md5`, `orig_pcm_md5`, `error_code`；`--restore` 另含 `format` (`flac`/`wav`), `output`, `out_bytes`, `restored_verified`, `restore_rt`。

---

## 5. 核心规格与安全规则

- **核心码率预算口径**：`budget_bytes = round(K * 1000 * duration_seconds / 8)`。`core_bytes` 仅统计 4 字节 `fLaC` 魔数、38 字节 `STREAMINFO` 和全部最终 FLAC 帧；标签、封面与 `SEEKTABLE` 另计。未设码率上限时 `budget_bytes` 为 `0`。
- **末步预算修正**：若实测帧长超出预算缺口 `b > 0`，编码器在缓存候选中最小化 `d / min(s, b)`（`s` 为单帧节省字节，`d` 为加权失真增量）并重新校验最终码流；不可行则报错退出且不写盘。
- **双流安全与防覆盖**：生成 `.flatflacc` 后先在内存中独立解码并逐样本比对原始 PCM，全部一致后按“先 `.flatflacc`、后 `.flac`”顺序分别提交，主文件提交失败时自动回滚新建的 `.flatflacc`。`--verify-pair` 与 `--restore` 遇到任何 CRC-32、SHA-256、MD5、长度或有符号满幅越界错误均直接退出且不产出文件。格式细节见 [DUALSTREAM_FORMAT.zh-CN.md](DUALSTREAM_FORMAT.zh-CN.md)。
- **防二次压缩**：默认通过 `ENCODER` 标签与前 32 帧变化型 `wasted_bits` 拦截已处理音频（不会误伤 16-in-24 / 20-in-24 常量零填充母带）；需要强制处理时加 `-f`。

---

## 6. 源码构建与回归测试

```sh
# Linux x86_64 原生编译（GCC/Clang + 运行时 libFLAC，无需 GPU SDK）
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 全平台打包（需 ziglang、PyQt6、PyInstaller，设置 FLATFLAC_DLL）
python src/native/build_all.py

# 回归测试（需 NumPy、SoundFile 与 flac；可用 FLAC_TEST_BIN 指定 flac 路径）
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python tests/test_dualstream.py
```
