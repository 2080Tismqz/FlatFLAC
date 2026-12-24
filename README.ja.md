# FlatFLAC

**1.2.0 (S24)** CPU と精密 GPU の固定ビットレートモードで探索下限に集中した場合、細かい量子化候補を追加します。サイズを増やさず、重み付き誤差と総二乗誤差を減らし、内部ブロックの平均と P01、P10 を維持する場合だけ採用します。処理時間が延びる場合があります。SNR モードは従来通りです。

**1.2.0 更新（S20）** 曲ごとの CPU 計測スレッド数は既定で 8 です。`--workers` で 1～16 を指定できます。GUI の保存済み設定は維持されます。ビットレート上限で SNR 目標に届かない場合は、量子化候補を追加計測して再配分します。`partial_snr_capped` は改善後も目標未達であることを示します。GPU 精密化で上限を超えた場合も追加計測して再試行します。

**1.2.0** --snr または --auto と --max-bitrate を併用して目標 SNR に届かない場合、CPU と GPU（Vulkan、OpenCL の精密化あり）で測定済みの FLAC フレームを再配分します。JSON の snr_recovered は上限内で目標を達成したことを示します。条件を満たせない場合はビットレート上限を優先します。

[English](README.md) | [简体中文](README.zh-CN.md) | **日本語**

**[CLI + GUI 1.2.0](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0)** · Windows x64 / Debian 12 amd64 · [GUI.md](cli/GUI.md)

**GUI は既定でミュージックフォルダーに保存します。** 元のファイル名に .flac を付け、重複時は ` (1)`、` (2)` を追加します。CLI は `--auto-rename` に対応し、どちらも 96 kHz を扱えます。

ファイルやフォルダーをドロップし、平均ビットレートか曲全体の SNR を選びます。45、55、65 dB のプリセットは全チャンネルの曲全体のエネルギーから計算します。ビットレート上限が優先されます。**非可逆処理のため、原本を保存してください。**

[FlatFLAC-1.2.0-python.zip](https://github.com/2080Tismqz/FlatFLAC/releases/download/v1.2.0/FlatFLAC-1.2.0-python.zip) · [Python CPU 版の導入方法](cli/PORTABLE.md)

![FlatFLAC GUI（英語）](docs/gui.png)

標準 `libFLAC -8`（RFC 9639）向けの決定論的・ゼロパラメータ整数 RDO プリプロセッサ（Vulkan Compute / OpenCL GPU ハイブリッド加速対応）。  
**100% 標準 `.flac` 再生互換**と完全なメタデータ/ジャケット保持を保ったまま、無タグ `libFLAC -8`（`block 4096`；FlatFLAC は `block 2048`）比で容量を **42%–78%** 削減（22 曲 55 dB SNR 平均ビットレート **67.3%** 削減）。`--snr 55` で **`29–38× RT`（CPU）**、**`44–56× RT`（Vulkan GPU 精密モード、CPU 比ビットレート差 `0.00%–0.04%`；`--no-gpu-refine` で `67–82× RT`）** を達成します。

- **リリース（Win64 ZIP / Debian 12 `.deb`）**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0
- **公開 ABX テスト（EBU SQAM）**: https://2080tismqz.github.io/FlatFLAC/
- **CLI & GPU 仕様 (`v1.1`)**: [docs/CLI_SPEC_v1.1.md](docs/CLI_SPEC_v1.1.md) · **設計ノート**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## クイックスタート & CLI 仕様

[Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.2.0) からビルド済みバイナリを入手できます：
- **Windows x64** · `FlatFLAC-1.2.0-win64.zip` — ZIP をすべて展開し、`FlatFLAC-GUI.exe` を起動します。CLI は `flatflac.exe` です。
- **Debian 12 (amd64)** · `sudo apt install ./flatflac_1.2.0-3_amd64.deb` — アプリメニューから FlatFLAC を開くか、`flatflac-gui` を実行します。

```sh
# 単一ファイル（タグ・ReplayGain・ジャケット・SEEKTABLE を自動保持）
flatflac input.flac -o output.flac --auto balanced

# ディレクトリ一括処理 + GPU 常駐コンテキスト + 並列・安全オプション
flatflac music_in/ -o music_out/ --recursive -j 4 --auto balanced --skip-existing --keep-smaller

# FFmpeg パイプ連携（標準入力は全体 RDO のため RAM / 一時ファイルへバッファ）
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac
```

| オプション | 意味・単位 | 範囲 / プリセット | フォールバック・終了コード |
|---|---|---|---|
| `--auto` / `--snr` | 曲全体の全帯域 SNR 下限、dB（デコード後 `float64` 検証） | `compact` (45 dB) / `balanced` (55 dB) / `quality` (65 dB) / 任意 `> 0`、`--max-bitrate` 上限併用可 | 最小ファイル選択；完全無損失・無音は `exact=true, snr_db=null` |
| `--bitrate` | 曲全体の平均ビットレート上限、10 進 kbps | `> 0`（`--snr`/`--auto` と排他） | 無損失優先；不可能時は未出力で終了コード `3` |
| `--backend` | R-D 推定バックエンド（`--device <idx>`, `--no-gpu-refine`） | `auto`（既定）, `cpu`, `vulkan`, `opencl` | `auto` は `< 30 s` で CPU、長尺/一括で Vulkan → OpenCL → CPU；GPU は既定で `--gpu-refine` 有効、`--no-gpu-refine` 検証失敗時は `--gpu-refine` → `--backend cpu` へ自動フォールバック |
| 一括・安全 | `-r`, `-j N`, `--skip-existing`, `--keep-smaller`, `--in-place`, `--no-metadata`, `--force`, `--dry-run`, `--json` | `stdout` は音声（`-o -`）または JSON/NDJSON のみ | `0` 成功、`2` 引数/形式/再圧縮ガード、`3` 予算不可、`4` I/O・中断、`5` 一括部分失敗 |

**入出力仕様：** 44.1 / 48 / 96 kHz の 16/24-bit モノラル・ステレオ FLAC/WAV/AIFF に対応（非対応形式は終了コード `2` と `ffmpeg` パイプ例を表示）。`<name>.flac.flatflac.tmp` へ原子書き込みし `flac -s -t` で検証、既処理ファイル（タグ一致またはフレーム間で変動する `wasted_bits > 0`；16-in-24 等の定数パディング無損失音源は誤検知しません）の再圧縮を自動防止（`--force` で解除）。

---

## アルゴリズム & GPU ハイブリッド構成

1. **整数格子量子化（C + Rust、0 パラメータ）**：2,048 サンプル単位で `2^s` 整数格子へ量子化し、独立 L/R と厳密整数 Mid-Side を切替。聴覚心理ノイズシェイピングは不使用。
2. **R-D テーブル推定（CPU / Vulkan / OpenCL）**：
   - `--backend cpu`：プローブ横断キャッシュ + Rust MSE 割線校正 + メモリ内直接 λ 求解（`--snr 55` で **`29–38× RT`**、クロスプラットフォーム `max_abs_diff = 0`）。
   - `--backend vulkan` / `opencl`：GPU 1 回ディスパッチで厳密 64-bit 整数 MSE（`0.000e+00` 誤差・FP64 不使用）と `min(LPC-8, FIXED-2, FIXED-3, verbatim)` Rice ビット数を推定。既定の `--gpu-refine` がアフィン校正 + 境界 Top-3 候補のみ `libFLAC -8` で精査し、CPU 比ビットレート差 **`0.00%–0.04%`** を維持しつつ Quadro P2000 で **`44–56× RT`** を達成（`--no-gpu-refine` 指定時は **`67–82× RT`**）。

---

## ベンチマーク

*以下の数値はすべて客観指標であり、主観的透明性を主張するものではありません。*

### 1. 未知マスター 6 曲 vs. WavPack Hybrid & lossyWAV
4×24-bit + 2×16-bit（44.1/48 kHz）、共通品質重複区間での PCHIP BD-Rate（外挿なし；負の値ほど FlatFLAC が省容量）：

| 比較対象 | 0–20 kHz 帯域内 | 全帯域 SNR | SegSNR | P10 | P01 | HF LSD (4–20 kHz) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs. WavPack Hybrid** (`-h -x --use-dns`) | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs. lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs. lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

- **HF LSD が高い理由（`+16.79%` / `+18.25%`）**：高域ロールオフやローパスフィルタによるものでは**ありません**。HF LSD は対数比の誤差指標（低いほど良好）で、ほぼ無音の帯域にも大きい音と同程度の重みがかかります。WavPack との差分の **95.84%** は **12–20 kHz かつ −80 dB 未満の微小な谷** に集中しており、フラットな量子化ノイズが対数比を押し上げています（研究ブランチの公開 24-bit/96 kHz 6 曲では WavPack 比 **−7.29%** に逆転；[分解図](docs/assets/joint.png)）。聴感の確認は [Open ABX テスト](https://2080tismqz.github.io/FlatFLAC/) から行えます。

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="未知 6 曲の 0-20 kHz SNR レート歪み曲線" width="90%" />
</p>

### 2. 速度実測（`--snr 55`、CPU vs. Quadro P2000 Vulkan GPU）

| 曲目（`--snr 55`、音源非同梱） | 仕様 | 無タグ `FLAC -8` (`block 4096`) | v1.0 CPU | v1.1.1 CPU | **v1.1.1 Vulkan 精密モード** |
|---|---|---:|---:|---:|---:|
| ベートーヴェン《悲愴》第 1 楽章 | 16b / 44.1k | 461.1 kbps | 4.0× RT | 29.5× RT (`266.1k`) | **56.0× RT** (`266.2k`, **`+0.04%`**) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1 kbps | 4.9× RT | 35.7× RT (`401.3k`) | **52.2× RT** (`401.3k`, **`0.00%`**) |
| tayori — 方舟 | 24b / 48k | 1,799.2 kbps | 4.0× RT | 31.1× RT (`511.1k`) | **43.9× RT** (`511.1k`, **`0.00%`**) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4 kbps | 4.7× RT | 37.8× RT (`439.0k`) | **54.7× RT** (`439.0k`, **`0.00%`**) |

*（比較基準は `FlatFLAC (block 2048)` 対 無タグ `libFLAC -8 (block 4096)`。全 4 曲 `55.000–55.001 dB`・`flac -t` 合格、OpenCL も同一ビットレート。`--no-gpu-refine` 時は **`66.7–81.8× RT`** / `+0.47%–+2.05%`、デコード後 SNR 検証未達時は `--gpu-refine` → `--backend cpu` へ自動フォールバック。）*

全 22 曲サマリー（平均 **459.3 kbps** vs. 無タグ `libFLAC -8 (block 4096)` **1,403.6 kbps** = **−67.3%**、曲別 **42.3%–78.4%**；CSV 内の `auto55_rt` は `v1.0.0` 基準、上表 4 曲は `v1.1.1` 実測値）：[benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)。

55 dB の 22 曲の曲別削減率の平均は、同じブロック長 2048 では **64.70%**、無損失側 4096 では **64.65%** です。67.3% は平均ビットレートの比から算出しています。 [CSV](benchmarks/block_size.csv)

---

## オープンコミュニティ ABX 試聴デモ

公開 **EBU SQAM** 6 音源を用いたオープンコミュニティ向け試聴・ブラインドテストデモ（現在のサンプル数では正式な統計的結論には至りません）：**https://2080tismqz.github.io/FlatFLAC/**  
識別率（`X = A/B`・二項検定 *p* 値）と好みを分けて記録し、GitHub Issue 経由で自動集計します。

---

## 制限事項・ビルド・ライセンス

- 400–600 kbps の標準 FLAC 互換向けです（FLAC 互換不要な 128–256 kbps 配信は Opus を推奨）。
- **FLAC 固有仕様（ALAC 非対応）**：FLAC の `wasted_bits` シフトに依存するため標準 ALAC には直接移植できません（[ALAC 検証記録](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- ビルド：`python cli/windows.py`（Win64 ZIP）/ `sh cli/debian.sh`（Debian `.deb`、Vulkan SDK 不要）；テスト：`python -m unittest discover -s tests -v`。
- ソースコードは [Apache License 2.0](LICENSE)。[docs/audio/](docs/audio/README.md) の EBU Tech 3253 (SQAM) 音源は第三者テスト素材であり Apache-2.0 の対象外です（[NOTICE](NOTICE) 参照）。
