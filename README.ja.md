# FlatFLAC

[English](README.md) | [简体中文](README.zh-CN.md) | **日本語**

標準 `libFLAC -8` 向けの決定論的・ゼロパラメータ整数 RDO プリプロセッサ。  
**100% 標準 `.flac` 再生互換**を保ったまま、無タグ `libFLAC -8` 比でステレオ 16/24-bit 容量を **42%–78%** 削減（22 曲 55 dB SNR 平均 **67.3%** 削減）。曲全体のビットレート/SNR 制御を備え、CPU 中央値 **22.0× RT**（`14.5–26.2×`）で動作します。

- **リリース（Win64 ZIP / Debian 12 `.deb`）**: https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0
- **公開 ABX テスト（EBU SQAM）**: https://2080tismqz.github.io/FlatFLAC/
- **設計ノート・アブレーション・ニューラル不採用記録**: [docs/DESIGN_NOTES.md](docs/DESIGN_NOTES.md)

---

## クイックスタート & CLI 仕様

[Releases](https://github.com/2080Tismqz/FlatFLAC/releases/tag/v1.0.0) からビルド済みバイナリを入手できます：
- **Windows x64**：`flatflac-1.0.0-win64.zip` を展開し `flatflac.exe` を実行（Python/GPU 不要）。
- **Debian 12 (amd64)**：`sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
flatflac input.flac output.flac --bitrate 440
flatflac input.wav  output.flac --snr 55
flatflac input.flac output.flac --auto balanced --json
```

| オプション | 意味・単位 | 範囲 / プリセット | フォールバック・終了コード |
|---|---|---|---|
| `--bitrate` | 曲全体の平均ビットレート上限、10 進 kbps（FLAC コンテナ含む：`bytes <= round(kbps * 125 * frames / sr)`） | `> 0`（`--snr`/`--auto` と排他） | 無損失が予算内なら無損失を優先；不可能な場合はファイルを出力せず終了コード `3` |
| `--snr` | 曲全体の全帯域 SNR 下限、dB（デコード後ストリームで `float64` 検証） | `> 0` | 条件を満たす最小ファイルを選択；完全無損失・無音は `exact=true, snr_db=null` |
| `--auto` | `--snr` コントローラを共有する校正済みプリセット | `compact` (45 dB) / `balanced` (55 dB) / `quality` (65 dB) | 同等 `--snr` と同一出力；自動無損失フォールバック |
| `--json` | 構造化 JSON レポートを `stdout` へ出力（ログは `stderr`） | フラグ（`--workers 1..4` 既定 `3`、`--trace` 対応） | 終了コード：`0` 成功、`2` 引数/形式/パス不正、`3` 予算不可、`4` I/O・検証失敗 |

**入出力仕様（Contract）：** 非空ステレオ 16/24-bit、44.1/48 kHz の PCM WAV/FLAC のみ対応（モノラル、96 kHz、既存出力先、入出力同一パスは終了コード `2`）。同一ディレクトリの一時ファイルへ出力し `flac -s -t` 検証後に原子配置します。無損失が予算内の場合や無音は自動無損失フォールバック。`v1.0.0` ではタグ・シークテーブル・ジャケット画像はコピーされません。

---

## アルゴリズム概要

1. **整数格子量子化（C + Rust、0 パラメータ）**：2,048 サンプル単位で `2^s` 整数格子へ量子化し、フレームごとに独立 L/R と厳密整数 Mid-Side を切替（オーバーフロー時は L/R へフォールバック）。聴覚心理ノイズシェイピングは不使用。
2. **実測 `libFLAC -8` 計量**：候補フレームを標準 `libFLAC -8` で実測し、`(frame_index, shift)` 単位でフレームパケットをキャッシュ再利用。
3. **曲全体ラグランジュ配分（α = 0.8）**：曲全体で単一予算を最適配分し、静かな区間から高密度区間へビットを融通。
4. **近無損失低シフト補救**：ピアノ独奏など広ダイナミックレンジ音源で候補窓が縮退した際に低シフト（`k = 2`）を追加評価し、予算内で全体 MSE と P01 が改善する場合のみ採用。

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

### 2. 曲全体配分 vs. 区間予算
24-bit/48 kHz ボーカル曲（440 kbps）において、同一 `libFLAC -8`・L/R+M/S・α = 0.8 の単一変数比較で、曲全体配分は 5.46 秒区間予算に対し **+8.83 dB**（`52.59` vs. `43.76 dB`）改善しました（初期 L/R 専用 `libFLAC -5` 固定基線 `43.27 dB` 比では **+9.32 dB**）：

<p align="center">
  <img src="docs/assets/allocation.png" alt="曲全体配分と 5.46 秒区間予算の比較" width="86%" />
</p>

### 3. プライベート音源 22 曲 CLI サマリー（無タグ `libFLAC -8` 基準）
`flatflac.exe`（`v1.0.0`）による 22 曲実測（一時ファイルは計測後削除、プライベート音源非同梱；全 22 曲は [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv)）：
- **`--bitrate 440`**：`22/22` `flac -t` 合格、新規クリッピング `0`、速度中央値 **22.0× RT**（`14.5–26.2×`、CPU）。
- **`--auto balanced` (55 dB)**：`22/22` が `55.00–55.08 dB` に収束、平均 **459.3 kbps** vs. 無タグ `libFLAC -8`（block 4096）平均 **1,403.6 kbps** —— 平均 **67.3%** 削減（中央値 **70.8%**、曲別 **42.3%–78.4%**）。

| 代表曲（音源非同梱） | 仕様 | 無タグ `FLAC -8` | `--bitrate 440` SNR（速度） | `--auto balanced` (55 dB) |
|---|---|---:|---:|---:|
| Maurizio Pollini — ベートーヴェン《悲愴》第 1 楽章（ピアノ） | 16b / 44.1k | 461.1 kbps | **75.25 dB** (24.1×, rescue) | **266.1 kbps** (−42.3%, 55.00 dB) |
| YOASOBI — 群青（ポップ） | 24b / 48k | 1,859.3 kbps | 47.38 dB (18.7×) | **539.3 kbps** (−71.0%, 55.02 dB) |
| sasakure.UK — the EmpErroR（高密度 EDM） | 24b / 48k | 1,884.8 kbps | 41.65 dB (22.2×) | **630.4 kbps** (−66.6%, 55.00 dB) |

---

## 公開 ABX テスト

公開 **EBU SQAM** 6 音源のブラウザ ABX テスト（Web Audio 標準 FLAC 再生、クリック音なし切替）：**https://2080tismqz.github.io/FlatFLAC/**  
識別率（`X = A/B`・二項検定 *p* 値）と好みを分けて記録し、`abx-result` ラベル付き GitHub Issue 経由で GitHub Actions が自動集計します。

---

## 制限事項

- 400–600 kbps の標準 FLAC 互換・高波形忠実度向けであり、FLAC 互換不要な 128–256 kbps 配信では Opus を推奨します。
- **FLAC 固有仕様（ALAC 非対応）**：FLAC のサブフレーム単位 `wasted_bits` シフトに依存するため、同フィールドを持たない標準 ALAC には直接移植できません（[ALAC 検証記録](docs/DESIGN_NOTES.md#6-why-flatflac-does-not-port-to-standard-alac)）。
- `v1.0.0` は 44.1/48 kHz ステレオ 16/24-bit WAV/FLAC のみ対応。タグ・画像は `metaflac` 等で別途付与してください。

---

## ビルド方法とライセンス

```sh
# Windows x64 ポータブル版（Python 3.12, Rust, ziglang, libFLAC.dll, flac.exe が必要）
python cli/windows.py

# Debian 12 amd64 .deb（gcc, rustc, python3, libflac12, flac が必要）
sh cli/debian.sh
```

Windows（`libFLAC 1.5.0`）と Debian（`libflac12 1.4.2`）間でデコード PCM の完全一致（`max_abs_diff = 0`）を検証済み。  
[Apache License 2.0](LICENSE)。公開 ABX 音源は EBU SQAM テスト素材を使用しています。
