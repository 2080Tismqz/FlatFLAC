<p align="left">
  <img src="docs/assets/icon.png" alt="FlatFLAC" width="52" align="left" style="margin-right: 14px;" />
  <strong>FlatFLAC</strong><br/>
  <a href="README.md">English</a> | <a href="README.zh-CN.md">简体中文</a> | <strong>日本語</strong><br/>
  <a href="https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1"><strong>v1.4.1 ネイティブ C11 CLI + スタンドアロン GUI</strong></a> · Windows x64 / Linux x86_64
</p>

<br clear="left"/>

FlatFLAC は既存の FLAC デコーダでそのまま再生できる標準 FLAC（RFC 9639）を生成する非可逆 PCM 前処理ツールです。典型ビットレートは 400-600 kbps（無損失 FLAC 比 約 50-70% 削減）、決定論的サンプル誤差上界、平坦量子化（ノイズシェーピングなし）、任意の可逆 DualStream（`.flatflacc`）、ネイティブ C11 AVX2 / Vulkan / OpenCL 実装を備えます。

> 既定は非可逆処理です。原本を保管するか、`--dualstream` で `.flac` と `.flatflacc` の両方を保存してください。

[リリース (v1.4.1)](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1) · [公開 ABX デモ](https://2080tismqz.github.io/FlatFLAC/) · [GUI ガイド](cli/GUI.md) · [CLI 仕様](docs/CLI_SPEC_v1.4.md) · [DualStream 仕様](docs/DUALSTREAM_FORMAT.md) · [設計ノート](docs/DESIGN_NOTES.md) · [変更履歴](CHANGELOG.md)

---

## インストール

[GitHub Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.4.1) から環境に合わせてダウンロードします：

| 環境 | パッケージ | サイズ | 備考 |
|---|---|---:|---|
| Windows x64（GUI + CLI） | `flatflac-1.4.1-win64-standalone.zip` | 22.9 MiB | 自己完結型（`FlatFLAC-GUI.exe` + `flatflac.exe`）、Python / Qt 不要 |
| Windows x64（CLI のみ） | `flatflac-1.4.1-win64-cli.zip` | 0.4 MiB | ネイティブ `flatflac.exe` + `libFLAC.dll` |
| Debian / Ubuntu（GUI + CLI） | `flatflac-desktop_1.4.1-1_amd64.deb` | 0.17 MiB | `sudo apt install ./flatflac-desktop_1.4.1-1_amd64.deb` |
| Debian / Ubuntu（CLI のみ） | `flatflac_1.4.1-1_amd64.deb` | 0.14 MiB | サーバー向け、X11 / Qt / Vulkan の必須依存なし |
| 汎用 Linux（x86_64） | `flatflac-1.4.1-linux-amd64.tar.gz` | 0.17 MiB | ポータブル版（glibc 2.28+、システム `libFLAC`） |

**動作要件：** `x86-64-v3` CPU（AVX2 + FMA3 + BMI2）。GPU アクセラレーションは実行時に Vulkan 1.1 または OpenCL 1.2 を動的ロードするため、GPU SDK は不要です。

---

## デスクトップ GUI

![FlatFLAC 1.4.1 GUI](docs/gui.png)

**DualStream の保護。** エンコード時に主ファイルと補正データを検証します。元の PCM を復元するには両方を保管してください。`--force` を指定しても既存のペアは上書きされません。別名または `--skip-existing` を使用してください。GUI は両方に同じ連番を付けます。

- **キューとサイズ比較：** ファイルやフォルダーをドラッグ＆ドロップすると、曲ごとと合計の圧縮前後サイズを表示します。サイズにカーソルを合わせると正確なバイト数、ビットレートに合わせるとコア予算と余量を確認できます。
- **安全な書き出し：** 既定の出力先は `flatflac_output`。同名ファイルがある場合は実行前に連番案を一括確認します。行をダブルクリックすると元フォルダーを開き、**Open Output** で出力先へ移動できます。
- **プリセットとハードウェア選択：** ワンクリック品質設定（`50 / 55 / 60 dB`・カスタム SNR・ビットレート上限）、旧型機器向けの **Compat (2048)**、デバイス名指定が可能な `Auto / CPU / GPU (Vulkan / OpenCL)` を備えます。
- **DualStream タブ：** 任意の `.flatflacc` 補正ファイル生成、CRC-32 / SHA-256 / MD5 検証、ワンクリック無損失復元（タグ保持 FLAC / WAV）。
- **内蔵 Analyze タブ：** 出力と無損失原本を並べて高速デコード・歪み・クリップ・誤差上界を検証できます。

---

## CLI クイックスタート

```sh
# 1. 単一ファイル（既定 55 dB balanced、タグ・ジャケット・SEEKTABLE 保持 + MD5/誤差上界検証）
flatflac input.flac -o output.flac --auto balanced --verify

# 2. 互換モード（固定 2048 サンプルフレーム、旧型車載機・DAP・一部 Android 向け）
flatflac input.flac -o output.flac --auto balanced --compat --verify

# 3. フォルダー再帰一括処理（4 並列 + 既存スキップ + 大きくなる場合は原本保持）
flatflac music_in/ -o music_out/ -r -j 4 --auto balanced --skip-existing --keep-smaller

# 4. FFmpeg パイプ連携（全曲バッファリング後にグローバル配分を実行）
ffmpeg -i input.m4a -c:a flac -ar 48000 -ac 2 -f flac - | flatflac - --snr 55 --max-bitrate 520 -o out.flac

# 5. 歪み・適合性スタンドアロン監査（AVX2 計算 約 9–15 ms）
flatflac output.flac --analyze input.flac --json

# 6. DualStream 可逆アーカイブ（.flac + .flatflacc、CRC-32 + SHA-256 + MD5 検証）
flatflac input.flac -o song.flac --auto balanced --dualstream --verify
flatflac --verify-pair song.flac --json
flatflac --restore song.flac -o restored.flac   # または -o restored.wav
```

### 主なオプション

| オプション | 既定値 | 説明 |
|---|---|---|
| `--auto <preset>` | `balanced` | 曲全体の SNR プリセット：`compact` (50 dB)、`balanced` (55 dB)、`quality` (60 dB) |
| `--snr <dB>` | — | 曲全体の SNR 下限を指定（10–130 dB、実測値は目標を上回る場合あり） |
| `--bitrate <kbps>` | — | コア音声部の平均ビットレート上限（10 進 kbps、`> 32`、`--auto`/`--snr` と排他） |
| `--max-bitrate <kbps>` | — | `--auto` / `--snr` 併用時の上限ビットレート（上限を優先） |
| `--compat` | オフ | 固定 2048 サンプル（`blocking_strategy=0`）で可変ブロック非対応機器に対応 |
| `--backend <mode>` | `auto` | `auto` / `cpu` / `vulkan` / `opencl`（`auto` は `< 15 s` で CPU、長尺で Vulkan → OpenCL → CPU） |
| `--device <idx>` / `--list-devices` | `0` | GPU デバイス番号の指定、または検出済み CPU/GPU の JSON 出力 |
| `-r`, `-j <N>`, `-w <N>` | `1`, 最大 `8` | 再帰処理、同時実行ファイル数、全体で共有する CPU ワーカースレッド上限 |
| `--verify` / `--analyze <ref>` | オフ | プロセス内 `libFLAC` CRC/MD5 デコード + マルチスレッド AVX2 歪み・クリップ・誤差上界検証 |
| `--dualstream`, `--correction <path>` | オフ | 標準 `.flac`（バイト同一）に加え、CRC-32 + SHA-256 + MD5 保護付き `.flatflacc` 補正ファイルを生成 |
| `--verify-pair <main>`, `--restore <main>` | — | `.flac` + `.flatflacc` の整合性検証およびビット完全な無損失 `.flac`（タグ/画像保持）または `.wav` への復元 |
| `--skip-existing`, `--keep-smaller`, `--in-place`, `-f`/`--force`, `--dry-run` | オフ | 一括処理の安全スイッチ（`--keep-smaller` は縮小しない場合に元 FLAC を保持） |
| `--no-metadata`, `--no-encoder-tag`, `--json`, `-q` | オフ | メタデータ除外、`stdout` への JSON/NDJSON 出力（ログは `stderr`） |

### 入出力と安全保証

- **対応形式：** 44.1 / 48 / 96 kHz・16/24-bit・モノラル/ステレオの FLAC / WAV / AIFF（非対応形式は終了コード `2` でコピー可能な `ffmpeg` パイプコマンドを表示；FLAC 末尾の余分な ID3v1/APEv2 バイトも安全に処理）。
- **アトミック書き込みとメタデータ：** `.flatflac.tmp` 経由で置換（`SIGINT`/`SIGTERM` 時に自動削除）。タグ・ReplayGain・ジャケット・Cuesheet を保持し `SEEKTABLE` を再構築、`ENCODER` / `ENCODER_ORIG` を記録します。
- **再圧縮ガード：** 既存の FlatFLAC / lossyWAV 出力の再処理を既定で防止（`--force` で解除）。16-in-24 / 20-in-24 のゼロ詰め無損失マスターを誤検知しません。
- **ビットレート予算の対象：** `--bitrate` と `--max-bitrate` は 42 バイトの FLAC ヘッダーと全音声フレーム（`--json` の `core_bytes` と `budget_bytes`）を厳密に制限し、タグ・画像・`SEEKTABLE` は別加算です。
- **終了コード：** `0` 成功 · `2` 引数/形式エラー・再圧縮ガード · `3` 符号化/検証失敗 · `4` I/O・中断 · `5` 一括処理の一部失敗。

---

## 仕組み

1. **曲全体のビット配分：** 曲全体をバッファリングし、パワー重み付け歪みで静かな部分の音質を保ちつつ、決定論的なサンプル誤差上界とゼロ新規クリップを保証します。
2. **チェッカーボード量子化：** ステレオの和・差（Mid/Side）空間で丸めることで、FLAC の Mid/Side モードとサブフレーム単位の `wasted_bits` 末尾ゼロ除去がパリティ競合なしに噛み合います。
3. **標準 FLAC フレーミングと精査：** RFC 9639 Streamable Subset の可変ブロック長（512–4608 サンプル、`--compat` は固定 2048）、複数窓選択、有界残差精査を行い、書き出し前に最終フレーム長で予算を確認します。
4. **CPU / GPU ハイブリッド選別：** 15 秒以上の曲では組み込み Vulkan 1.1 / OpenCL 1.2 カーネルで候補選別を高速化し、最終サイズ計測・精査・MD5 検証は常に CPU `libFLAC` で実行します（再現性重視の広域探索は `--backend cpu --equal-screen`）。

詳細なアルゴリズム・DualStream 残差設計・JSON 仕様は [docs/CLI_SPEC_v1.4.md](docs/CLI_SPEC_v1.4.md)、[docs/DUALSTREAM_FORMAT.md](docs/DUALSTREAM_FORMAT.md) および [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md) を参照してください。

---

## ベンチマーク

コア予算超過 `0`・新規クリップ `0`・誤差上界違反 `0`・`flac -t` 100% 合格での実測値です。

### 1. 公開ベンチマーク（公開 18 抜粋 + 公開フルサイズ 10 曲）

公開音源で評価：18 抜粋（EBU SQAM 16b/44.1k ×12、Open Goldberg 24b/96k ×2、Live Music Archive 24b/96k ×4）とフルサイズ 10 曲（40.2 分：MUSDB18-HQ 16b/44.1k 5 曲 + Live 24/96 5 曲）。単一パス WavPack Hybrid（`-h -x`）と lossyWAV + FLAC -8 をシェーピングなし（`-s0`, `-s o`）・ありの両方で比較しています（曲別平均の共通重複区間 BD-Rate、負値ほど FlatFLAC が省容量、`[n]` は部分重複；[外部比較 CSV](benchmarks/public_external_v140.csv)、[内部アブレーション CSV](benchmarks/public_internal_v140.csv)）：

| コーパス | 比較対象 | 重み付き歪み | 0–20 kHz 帯域内 | 弱音部 P10 | 4–20 kHz LSD |
|---|---|---:|---:|---:|---:|
| **18 抜粋** *(n=17)* | WavPack（シェーピングなし `-s0`） | **−13.00%** | **−7.67%** | **−15.84%** | **−0.25%** |
| **18 抜粋** *(n=17)* | WavPack（シェーピングあり `--use-dns`） | **−17.17%** | **−15.06%** | **−19.66%** | +1.74% |
| **18 抜粋** *(n=17)* | lossyWAV（シェーピングなし `-s o`） | **−18.41%** | **−15.04%** | **−21.43%** | **−6.18%** |
| **18 抜粋** *(n=17)* | lossyWAV（シェーピングあり） | **−25.77%** | **−25.38%** | **−28.19%** | +1.19% |
| **5 曲 MUSDB18-HQ** *(16b/44.1k)* | WavPack（シェーピングなし `-s0`） | **−7.29%** | **−5.56%** | **−10.47%** | +4.49% |
| **5 曲 MUSDB18-HQ** *(16b/44.1k)* | WavPack（シェーピングあり `--use-dns`） | **−10.95%** | **−10.27%** | **−13.77%** | +12.42% |
| **5 曲 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV（シェーピングなし `-s o`） | **−21.28%** | **−20.92%** | **−26.18%** | **−7.45%** |
| **5 曲 MUSDB18-HQ** *(16b/44.1k)* | lossyWAV（シェーピングあり） | **−27.74%** | **−28.28%** | **−31.92%** | **−0.89%** |
| **5 曲 Live 24/96** | WavPack（シェーピングなし `-s0`） | **−7.67%** | +0.68% | **−12.65%** | +1.45% |
| **5 曲 Live 24/96** | WavPack（シェーピングあり `--use-dns`） | **−13.72%** | +4.05% | **−18.36%** | **−0.25%** |
| **5 曲 Live 24/96** | lossyWAV（シェーピングなし `-s o`） | **−22.69%** `[4]` | **−8.59%** `[4]` | **−22.84%** `[2]` | **−7.31%** `[5]` |
| **5 曲 Live 24/96** | lossyWAV（シェーピングあり） | **−28.82%** `[2]` | **−21.55%** `[4]` | **−26.97%** `[1]` | +9.42% `[5]` |

<p align="center">
  <img src="docs/assets/benchmarks_v140.png" alt="FlatFLAC v1.4.0 MUSDB18-HQ レート歪み曲線と局所 SNR" width="96%" />
</p>

- 静かな暗騒音や MC を含む 24-bit/96 kHz ライブ録音では、曲全体のパワー重み付けにより弱音部へビットが配分されるため（P10 は `-12.65%`〜`-18.36%`）、非重み付けの曲全体帯域内ビットレートは WavPack 比 `+0.68%` / `+4.05%` となります。シェーピング有効の WavPack 比 4-20 kHz LSD（MUSDB18-HQ で `+12.42%`）は、SQAM 12 音源（予算 60%）で純差分の 99.4% が `-80 dBFS` 未満の帯域に由来します。
- 構成別効果（固定 2048 正方格子比）：チェッカーボード量子化のみで両セット `-0.86%`（サイド系無効時は `+0.09%` / `0.00%`）、`--compat` 全体で `-1.59%` / `-0.93%`、可変ブロック全体で `-3.11%` / `-1.67%`。
- 公開フル 10 曲の CPU 速度：中央値 23.7x RT（既定 `±1` 可変ブロック）、44.0x RT（`--compat` 固定 2048）、10.4x RT（`--equal-screen`）。

### 2. ローカル速度（`--snr 55`）・削減率・DualStream

- **テスト環境：** Intel Xeon E-2176M @ 2.70 GHz（6C/12T）、48 GB DDR4-2667、NVIDIA Quadro P2000 Max-Q（4 GB、ドライバ 582.99）、Windows 11 LTSC 24H2（Build 26100.10251）。実速度は CPU・GPU・メモリ帯域・ドライバにより異なります。
- **フルサイズ 4 曲（`--snr 55 --verify`、合計 23 分、エンコード速度倍率・出力 kbps；[CSV](benchmarks/throughput4_v140.csv)）：**

| 曲目 | 仕様 | 無損失 `FLAC -8` | CPU AVX2 | Vulkan | OpenCL | `--compat`（VK / CPU） |
|---|---|---:|---:|---:|---:|---:|
| ベートーヴェン《悲愴》第 1 楽章 | 16b / 44.1k | 461.1k | 24.5× (`256.2k`) | **34.6× (`256.1k`)** | 32.6× (`256.1k`) | **39.2×** / 37.0× (`260.9k`) |
| RADWIMPS — 正解 (18FES ver.) | 16b / 44.1k | 821.1k | 43.8× (`396.4k`) | **44.9× (`396.4k`)** | 42.4× (`396.4k`) | 76.6× / **83.2×** (`399.9k`) |
| tayori — 方舟 | 24b / 48k | 1,799.2k | 38.0× (`506.7k`) | **44.2× (`506.2k`)** | 41.3× (`506.2k`) | 76.5× / **82.7×** (`510.9k`) |
| 古川本舗 & 25時 — 君の夜をくれ | 16b / 44.1k | 881.4k | 45.2× (`436.1k`) | **50.4× (`435.7k`)** | 42.3× (`435.7k`) | **79.2×** / 66.7× (`438.4k`) |

- **単体 `--analyze`：** 4 曲の AVX2+FMA3 計算は 9.5-45.9 ms（2 ファイルの `libFLAC` デコード込みで 0.45-1.41 秒）。
- **22 曲ライブラリ（`--auto balanced`、55 dB）：** 平均ビットレートは `FLAC -8 (block 4096)` の 1,403.6 kbps から 454.2 kbps（総比 `-67.6%`、曲別平均 `65.1%`、範囲 `44.4%-79.1%`；[CSV](benchmarks/private_benchmark.csv)、[ブロック長比較](benchmarks/block_size.csv)）。
- **DualStream（`.flatflacc`、`--snr 55`）：** `FLAC -8` 比のペア増分は `+0.76%`（16-in-24）、`+2.3%-4.0%`（通常 44.1k/48k）、`+9.8%-13.9%`（静かな音源 / 96k）。検証付き復元は 61-176x RT（WAV）/ 30-94x RT（FLAC）（[設計ノート](docs/DESIGN_NOTES.md#9-v141-mono-rail-certification--reversible-dualstream-flatflacc)）。

---

## 公開 ABX デモ

公開 EBU SQAM 6 音源の Web Audio ネイティブ FLAC ブラインドテスト：https://2080tismqz.github.io/FlatFLAC/

---

## 制限事項

- **Opus を選ぶべき場面：** FlatFLAC は標準 FLAC 互換が必要な 400–600 kbps 向けです。FLAC 互換が不要な 128–256 kbps 配信には Opus を推奨します。
- **FLAC 固有設計（ALAC 非対応）：** FLAC の `wasted_bits` シフトに依存するため、同機構を持たない標準 ALAC に適用すると逆にサイズが増加します（[詳細分析](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- **ハードウェアと対応形式：** ビルド済み x86_64 バイナリは AVX2+FMA3+BMI2（`x86-64-v3`）が必要で、44.1 / 48 / 96 kHz・16/24-bit・モノラル/ステレオ PCM にネイティブ対応します。

---

## ソースからのビルドとテスト

```sh
# Linux x86_64 ネイティブビルド（gcc/clang と実行時 libflac が必要、Vulkan/OpenCL SDK 不要）
bash src/native/build_linux.sh

# Windows x64 + Linux x86_64 パッケージング（Python 3.12, ziglang, PyQt6, PyInstaller；FLATFLAC_DLL を指定）
python src/native/build_all.py

# 回帰テスト
python src/native/test_c_cli.py
python src/native/test_gui_controls.py
python src/native/test_gui_queue.py src/native/dist/win64-cli/flatflac.exe
python src/native/test_limits.py src/native/dist/win64-cli/flatflac.exe cpu vulkan opencl
python tests/test_dualstream.py
```

## ライセンス

ソースコードは [Apache License 2.0](LICENSE) で公開されています。[docs/audio/](docs/audio/README.md) 配下の EBU Tech 3253 (SQAM) 音源は第三者テスト素材であり Apache-2.0 の対象外です（[NOTICE](NOTICE) 参照）。
