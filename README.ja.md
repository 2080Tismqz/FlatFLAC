<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <a href="README.md">English</a> | <a href="README.zh-CN.md">简体中文</a> | <strong>日本語</strong><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0"><strong>v1.3.0 ネイティブ C11 CLI + スタンドアロン GUI</strong></a> · Windows x64 / Linux x86_64 · <a href="cli/GUI.md">GUI.md</a>
</p>

<br clear="left"/>

標準 `libFLAC -8`（RFC 9639）向けの決定論的・ゼロパラメータ整数 RDO プリプロセッサ。`v1.3.0` では完全な **純 C11（Python 非依存）** へ刷新し、**AVX2+FMA3**、マルチブロック長 **Vulkan 1.1 SPIR-V** / **OpenCL 1.2** GPU 加速、旧型機器向け固定 2048 ブロック **`--compat`** モード、ミリ秒級マルチスレッド AVX2 `--analyze` 監査機能を搭載しました。

**100% 標準 `.flac` 再生互換**・完全なメタデータ/ジャケット保持・新規クリップ `0`・単一サンプル $T_{ijh}$ 違反 `0` を保ったまま、無タグ `libFLAC -8 (block 4096)` 比で容量を **44.4%–79.1%** 削減（22 曲 55 dB SNR 平均ビットレート **67.6%** 削減、中央値 **`44.9× RT`**）。**非可逆処理のため、原本を保存してください。**

![FlatFLAC 1.3.0 GUI](docs/gui.png)

- **リリース（Win64 スタンドアロン ZIP / Win64 CLI / Linux `.deb`・`.tar.gz`）**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0
- **公開 ABX テスト（EBU SQAM、v1.3.0 音源に更新済）**: https://2080tismqz.github.io/FlatFLAC/
- **CLI & 仕様 (`v1.3`)**: [docs/CLI_SPEC_v1.3.md](docs/CLI_SPEC_v1.3.md) · **設計ノート**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## クイックスタート & CLI 仕様

[Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.3.0) からビルド済みバイナリを入手できます：
- **Windows x64（スタンドアロン GUI + CLI）** · `flatflac-1.3.0-win64-standalone.zip`（約 21.9 MB）— Python・Qt 不要。展開して `FlatFLAC-GUI.exe` を起動、CLI は `flatflac.exe`。
- **Windows x64（CLI のみ）** · `flatflac-1.3.0-win64-cli.zip`（約 0.4 MB）— ネイティブ C11 `flatflac.exe` + `libFLAC.dll`。
- **Debian / Ubuntu（デスクトップ GUI + CLI）** · `sudo apt install ./flatflac-desktop_1.3.0-1_amd64.deb` — `/usr/bin/flatflac`、`/usr/bin/flatflac-gui`、アイコン、`.desktop` を導入（`libvulkan1`・`ocl-icd-libopencl1` は `Suggests:`）。
- **Debian / Ubuntu（ヘッドレス CLI のみ）** · `sudo apt install ./flatflac_1.3.0-1_amd64.deb` — X11/Qt/Vulkan 依存なし。
- **汎用 Linux（x86_64、glibc 2.28+）** · `flatflac-1.3.0-linux-amd64.tar.gz` — ポータブル版。

```sh
# 単一ファイル（可変ブロック長 DAG、タグ・ジャケット・SEEKTABLE 自動保持）
flatflac input.flac -o output.flac --auto balanced --verify

# 互換モード（固定 2048 ブロック blocking_strategy=0、旧型車載機・DAP 向け）
flatflac input.flac -o output.flac --auto balanced --compat --verify

# ディレクトリ一括処理 + GPU 常駐コンテキスト
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# FFmpeg パイプ連携
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# マルチスレッド AVX2+FMA3 品質・適合性監査（約 9–15 ms）
flatflac output.flac --analyze input.flac --json
```

| オプション | 意味・単位 | 範囲 / プリセット | フォールバック・終了コード |
|---|---|---|---|
| `--auto` / `--snr` | 曲全体の全帯域 SNR 下限（dB） | `compact` (50 dB) / `balanced` (55 dB) / `quality` (60 dB) / 任意 `> 10`、`--max-bitrate` 上限併用可 | 曲全体 SNR を厳密収束；完全無損失は `is_lossless=true` |
| `--bitrate` | 曲全体の平均ビットレート上限（10 進 kbps） | `> 32`（`--snr`/`--auto` と排他） | 無損失優先；不可能時は終了コード `3` |
| `--compat` | 固定 2048 ブロック互換モード（`--fixed-blocksize`） | `blocking_strategy=0`、`min_blocksize == max_blocksize == 2048` | 可変ブロック長を無効化し旧型機器へ完全互換（`45–95× RT`） |
| `--backend` | 計算バックエンド（`--device <idx>`, `--list-devices`） | `auto`（既定）, `cpu`, `vulkan`, `opencl` | `auto` は `< 15 s` で CPU、長尺で Vulkan → OpenCL → CPU；GPU ライブラリは実行時動的ロード |
| `--verify` / `--analyze` | プロセス内 `libFLAC` CRC/MD5 検証 + 8 スレッド AVX2 監査 | SNR・SegSNR・P10・P01・クリップ・$T_{ijh}$ 上界を検証 | 不整合・クリップ・$T_{ijh}$ 違反時は終了コード `3` |
| 一括・安全 | `-r`, `-j N`, `-w N`, `--skip-existing`, `--keep-smaller`, `--in-place`, `--no-metadata`, `--force`, `--dry-run`, `--json` | `stdout` は音声（`-o -`）または JSON/NDJSON のみ | `0` 成功、`2` 引数/形式/再圧縮ガード、`3` 失敗、`4` I/O・中断、`5` 一括部分失敗 |

---

## ベンチマーク

*以下の数値はすべて客観指標であり、主観的透明性を主張するものではありません。*

### 1. 未知マスター 6 曲 vs. WavPack Hybrid・lossyWAV・FlatFLAC v1.1/v1.2
4×24-bit + 2×16-bit（44.1/48 kHz）、共通品質重複区間での PCHIP BD-Rate（外挿なし；負の値ほど v1.3.0 が省容量；[CSV](benchmarks/bd_summary_v130.csv)）：

| 比較対象（v1.3.0 対比） | 0–20 kHz 帯域内 | 全帯域 SNR | SegSNR | P10 | P01 | HF LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−17.74%** | **−17.13%** | **−4.65%** | **−19.12%** | **−18.64%** | +16.97% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.43%** | **−15.92%** | **−3.74%** | **−17.41%** | **−20.20%** | +15.73% |
| **24-bit vs. lossyWAV + FLAC -8** | **−31.11%** | **−30.27%** | **−17.23%** | **−32.85%** | **−34.26%** | +3.58% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.64%** | **−30.09%** | **−6.90%** | **−32.75%** | **−33.37%** | +5.55% |
| **24-bit vs. FlatFLAC v1.1/v1.2**（固定 2048） | **−1.02%** *(4/4)* | **−1.14%** *(4/4)* | **−1.08%** *(4/4)* | **−1.18%** *(4/4)* | **−1.30%** *(4/4)* | **−1.31%** *(4/4)* |
| **16-bit vs. FlatFLAC v1.1/v1.2**（固定 2048） | **−0.79%** *(2/2)* | **−0.83%** *(2/2)* | **−0.77%** *(2/2)* | **−0.75%** *(2/2)* | **−0.90%** *(2/2)* | **−1.20%** *(2/2)* |

- **HF LSD が高い理由（`+15.73%` / `+16.97%`）**：高域ロールオフやローパスフィルタによるものでは**ありません**。HF LSD は対数比の誤差指標（低いほど良好）で、ほぼ無音の帯域にも大きい音と同程度の重みがかかります。WavPack との差分の **96.69%** は **12–20 kHz かつ −80 dB 未満の微小な谷** に集中しており、フラットな量子化ノイズが対数比を押し上げています（公開 24-bit/96 kHz サブセットでは WavPack 比 **−7.29%** に逆転；[分解図](docs/assets/joint.png)）。聴感の確認は [Open ABX テスト](https://2080tismqz.github.io/FlatFLAC/) から行えます。

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="未知 6 曲の 0-20 kHz SNR レート歪み曲線" width="92%" />
</p>

<p align="center">
  <img src="docs/assets/v130_upgrade.png" alt="v1.3.0 圧縮効率改善とスループット推移" width="92%" />
</p>

### 2. 速度実測（`--snr 55`、C11 CPU vs. Quadro P2000 GPU）

| 曲目（`--snr 55`、音源非同梱） | 仕様 | 無タグ `FLAC -8` (`4096`) | v1.1.1 Vulkan | **v1.3.0 C11 CPU** | **v1.3.0 Vulkan** | **v1.3.0 Compat-VK** |
|---|---|---:|---:|---:|---:|---:|
| ベートーヴェン《悲愴》第 1 楽章 | 16b / 44.1k | 461.1k | 56.0× (`266.2k`) | 33.3× (`256.4k`) | **39.8× (`256.3k`)** | **45.1× (`261.0k`)** |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 52.2× (`401.3k`) | 52.4× (`396.5k`) | **54.4× (`396.5k`)** | **95.4× (`400.0k`)** |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 43.9× (`511.1k`) | 41.4× (`506.6k`) | **47.7× (`506.2k`)** | **77.4× (`510.8k`)** |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 54.7× (`439.0k`) | 48.2× (`436.1k`) | **47.1× (`435.8k`)** | **91.1× (`438.4k`)** |

全 22 曲サマリー（平均 **454.2 kbps** vs. 無タグ `libFLAC -8 (block 4096)` **1,403.6 kbps** = **−67.6%**、曲別 **44.4%–79.1%**、中央値 **`44.9× RT`**、全曲 `flac -t` 合格・クリップ `0`・$T_{ijh}$ 違反 `0`）：[benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。  
55 dB の 22 曲の曲別削減率の平均は `4096` 基準で **65.09%**、`2048` 基準で **65.15%** です（67.6% は平均ビットレート比）：[benchmarks/block_size.csv](benchmarks/block_size.csv)。

---

## オープンコミュニティ ABX 試聴デモ

公開 **EBU SQAM** 6 音源（**FlatFLAC v1.3.0** で更新済）を用いたオープンコミュニティ向け試聴・ブラインドテストデモ：**https://2080tismqz.github.io/FlatFLAC/**  
識別率（`X = A/B`・二項検定 *p* 値）と好みを分けて記録し、GitHub Issue 経由で自動集計します。

---

## 制限事項・ビルド・ライセンス

- 400–600 kbps の標準 FLAC 互換向けです（FLAC 互換不要な 128–256 kbps 配信は Opus を推奨）。
- **FLAC 固有仕様（ALAC 非対応）**：FLAC の `wasted_bits` シフトに依存するため標準 ALAC には直接移植できません（[ALAC 検証記録](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- ビルド：`sh src/native/build_linux.sh`（Linux ネイティブ）/ `python src/native/build_all.py`（Win64 + Linux クロスビルド、Vulkan SDK 不要）。
- ソースコードは [Apache License 2.0](LICENSE)。[docs/audio/](docs/audio/README.md) の EBU Tech 3253 (SQAM) 音源は第三者テスト素材であり Apache-2.0 の対象外です（[NOTICE](NOTICE) 参照）。
