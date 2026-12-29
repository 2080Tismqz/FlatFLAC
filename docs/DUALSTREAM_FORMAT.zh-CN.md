# FlatFLAC DualStream（`.flatflacc`）v1 格式规范

**状态**：稳定版（FlatFLAC 1.4.1+）  
**默认行为**：默认关闭（需显式开启 `--dualstream`）  
**校正副流扩展名**：`.flatflacc`（与标准 RFC 9639 `.flac` 主文件配对）

---

## 1. 设计约定

FlatFLAC DualStream 输出一对可逆双流文件：

1. **主文件（`<name>.flac`）**：与单流 FlatFLAC **逐字节完全一致**的标准 RFC 9639 FLAC 码流，任意现有 FLAC 播放器与解码器均可直接播放，不依赖 `.flatflacc`。**主文件为有损文件**（触发无损回退时除外），需同时保留两份文件才能无损恢复原始 PCM。
2. **校正副流（`<name>.flatflacc`）**：存储原始 PCM $X$ 与解码后主 FLAC PCM $Y$ 之间的精确有符号整数残差 $E[i] = X[i] - Y[i]$，并内置 **CRC-32 + SHA-256 + RFC 1321 MD5** 多重摘要核对。

由于配对绑定的是解码后的 PCM 摘要而非容器字节哈希，**对主 `.flac` 修改标签或封面不会破坏校验与还原**；而任意 1 比特音频篡改、错配同长副流、截断、尾部垃圾字节或有符号满幅溢出均会直接拒绝合并/还原。

---

## 2. 二进制容器结构

所有多字节整数均为**小端序（Little-Endian）**，固定文件头长度为 **140 字节**：

| 偏移 | 长度 | 类型 | 字段 | 说明 |
|---:|---:|---|---|---|
| `0` | 4 | `char[4]` | `magic` | ASCII `"FFDS"`（`0x46 0x46 0x44 0x53`） |
| `4` | 2 | `uint16` | `version` | 格式版本号，必须为 `1` |
| `6` | 2 | `uint16` | `header_bytes` | 文件头字节数，必须为 `140` |
| `8` | 4 | `uint32` | `flags` | Bit `0`：`FFDS_FLAG_ZERO`（`1` 表示全零残差无损配对）；其余保留位必须为 `0` |
| `12` | 4 | `uint32` | `sample_rate` | 采样率 Hz（`8000..384000`） |
| `16` | 1 | `uint8` | `bits` | 位深（`16` 或 `24`） |
| `17` | 1 | `uint8` | `channels` | 声道数（`1` 或 `2`） |
| `18` | 2 | `uint16` | `block_frames` | 残差块帧长（默认 `256`，合法范围 `16..4096`） |
| `20` | 8 | `uint64` | `total_frames` | 总 PCM 帧数（`> 0`） |
| `28` | 8 | `uint64` | `payload_bytes` | 紧随头部的载荷字节数（文件总长必须严格等于 `140 + payload_bytes`） |
| `36` | 32 | `uint8[32]` | `base_pcm_id` | `SHA-256("FFPC" \| u8(1) \| u32le(sr) \| u8(bits) \| u8(ch) \| u64le(frames) \| packed_Y)` |
| `68` | 32 | `uint8[32]` | `orig_pcm_id` | `SHA-256("FFPC" \| u8(1) \| u32le(sr) \| u8(bits) \| u8(ch) \| u64le(frames) \| packed_X)` |
| `100` | 16 | `uint8[16]` | `base_pcm_md5` | 交错小端 `packed_Y` 的 RFC 1321 MD5（与主 FLAC `STREAMINFO` MD5 一致） |
| `116` | 16 | `uint8[16]` | `orig_pcm_md5` | 交错小端 `packed_X` 的 RFC 1321 MD5（与还原无损 FLAC `STREAMINFO` MD5 一致） |
| `132` | 4 | `uint32` | `payload_crc32` | `payload[0 .. payload_bytes - 1]` 的 IEEE CRC-32 |
| `136` | 4 | `uint32` | `header_crc32` | `header[0 .. 135]` 的 IEEE CRC-32 |

---

## 3. 分块最优残差编码（尾随零剥离 + 截断二进制 + 菱形和差奇偶变换）

按每块 `bn = min(block_frames, total_frames - pos)` 帧分块：

- **立体声（`channels == 2`）**先写 1 字节块头 `sbh`：
  - `0x00`：双声道全零块（0 字节载荷）；
  - `0x01`：独立左右声道子块（先 L 后 R）；
  - `(tz << 2) | 0x02`（`tz ∈ [0..bits-1]`）：剥离公共 `tz` 个尾随零后执行精确无损的 **$qD_2$ 菱形和差奇偶双射**（$e_m = l_s + r_s$，$e_{s,h} = (l_s - r_s - (e_m \bmod 2)) / 2$，后接 $e_m$ 与 $e_{s,h}$ 两个子块）。
- **单声道（`channels == 1`）**直接写 1 个声道子块。

每个声道子块以 1 字节头（`mode = bh >> 6`, `param = bh & 0x3F`）择最小字节数：

- `0x00`（Mode 0）：**全零子块**，0 字节载荷；
- `0x40 | tz`（Mode 1）：**尾随零剥离 + 紧区间截断二进制（Truncated Binary）**，先右移 `tz` 位再写 `ZigZag LEB128(min_v)`、`uLEB128(max_v - min_v)` 及 LSB 优先前缀编码，彻底消除均匀量化边界 `+q/2` 处的整块 +1 bit 浪费；
- `0x80 | k`（Mode 2）：**Golomb-Rice 编码（`tz = 0`）**；
- `0xC0 | k`（Mode 3）：**移位 Golomb-Rice 编码（`tz > 0`）**，后跟 1 字节 `tz ∈ [1..bits-1]`。

所有子块末字节未用位必须为 `0`。

---

## 4. 严格核对与无损还原规则

`--verify-pair` 与 `--restore` 在产出任何文件前均强制执行：

1. 校验 `magic`、`header_crc32`、`version == 1`、`header_bytes == 140`、保留标志位、几何范围、精确长度（禁止截断或尾部附加字节）与 `payload_crc32`；
2. 解码主 `.flac` 得到 $Y$，同时核对 **`base_pcm_id`（SHA-256）** 与 **`base_pcm_md5`（RFC 1321 MD5）**，任一不符立即失败；
3. 严格按 `int64` 计算 $X'[i] = Y[i] + E[i]$，任何超出 $[-2^{b-1},\, 2^{b-1}-1]$ 的结果立即报错拒绝（严禁饱和截断）；
4. 对重建波形 $X'$ 同时核对 **`orig_pcm_id`（SHA-256）** 与 **`orig_pcm_md5`（RFC 1321 MD5）**，任一不符立即拒绝合并/还原；
5. `--restore` 输出 `.flac` 时继承主文件标签/封面/CUESHEET 并重建 `SEEKTABLE`，写入前先经进程内 `libFLAC` 完整解码并核对 `STREAMINFO` MD5 与逐样本一致性，全部通过后才原子提交目标文件；支持 `-o out.wav` 直接还原无压缩 WAV。
