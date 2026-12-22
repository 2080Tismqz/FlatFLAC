<div align="center">

# FlatFLAC

**デコーダを一切変えずに、標準 FLAC の容量を 40%–75% 削減。**  
*純粋な整数数学 · 曲全体のレート / SNR 制御 · 100% 標準 `.flac` 再生互換*

[English](README.md) | [简体中文](README.zh-CN.md) | **日本語**

🎧 **[オープン ABX ブラインドテストを試す (GitHub Pages)](https://2080tismqz.github.io/FlatFLAC/)** · 📦 **[v1.0.0 ダウンロード (Windows / Debian)](https://github.com/2080Tismqz/FlatFLAC/releases)**

</div>

---

## FlatFLAC とは？

24-bit / 16-bit のロスレス音源をスマホや DAP に詰め込みたいけれど、MP3 や Opus に変換して互換性や聴覚心理モデルのクセを気にするのは嫌——**「普通の `.flac` のまま、どんなプレイヤーでもそのまま再生できて、容量だけ半分以下にならないか？」**という発想から生まれたのが **FlatFLAC**（CLI: `flatflac`）です。

標準の `libFLAC -8` に渡す直前で、2,048 サンプルごとのフレームを $2^s$ 整数格子（独立 L/R と厳密な整数 Mid-Side の切り替え）に量子化し、**実際の FLAC フレームバイト数**を計測しながら曲全体で予算を最適配分します。

---

## クイックスタート

[Releases](https://github.com/2080Tismqz/FlatFLAC/releases) から実行ファイルを入手できます：
- **Windows x64**：`flatflac-1.0.0-win64.zip` を展開して `flatflac.exe` をそのまま実行（Python・GPU 不要）。
- **Debian 12 (amd64)**：`sudo apt install ./flatflac_1.0.0-1_amd64.deb`

```sh
# 1. ビットレート上限指定（曲全体の平均 kbps）
flatflac input.flac output.flac --bitrate 440

# 2. 曲全体の全帯域 SNR 下限指定（dB）
flatflac input.wav output.flac --snr 55

# 3. 自動プリセット（compact=45 dB / balanced=55 dB / quality=65 dB）
flatflac input.flac output.flac --auto balanced --json
```

> **ご注意**：FlatFLAC は**非可逆の前処理**を標準 FLAC コンテナに格納します（保存前に `flac -t` で自動検証）。無損失のまま予算に収まる場合や無音ファイルは自動的に完全無損失へフォールバックします。`v1.0.0` ではタグ・ジャケット画像はコピーされません。

---

## 自分の耳で確かめる（公開 ABX テスト）

公開素材 **EBU SQAM**（バイオリン、カスタネット、グロッケンシュピール、ピアノ、女性スピーチ、ポップス）を使ったクリック音なしのブラウザ ABX テストを用意しました：

👉 **[https://2080tismqz.github.io/FlatFLAC/](https://2080tismqz.github.io/FlatFLAC/)**

- Web Audio API で標準 `.flac` をそのまま同期再生（Space / `1`・`2`・`3` キー対応）。
- 「違いが分かるか（X の正答率）」と「どちらが好みか」を分けて記録し、二項検定の $p$ 値を算出します。
- 終了後に **GitHub Issue で結果を送信** すると、GitHub Actions が自動でコミュニティ統計へ集計します。

---

## ニューラルネットから「パラメータ 0 の純粋な数学」へ至った経緯

正直に言うと、このプロジェクトは深層学習の実験から始めました。ところが実測と試聴を重ねるうちに、AI の出番はきれいに消えていきました：

1. **第 1 世代 — Unrolled PGD ネット（約 10 万パラメータ）**：4 GB GPU で学習させたものの、単純な解析的格子量子化に敗北。
2. **第 2 世代 — Bark 聴覚心理シェイピング（5,649 パラメータ）**：数値上の NMR は優秀でしたが、ブラインド試聴で一発で見破られました。Bode の水床効果により 16–20 kHz を抑えたツケが 20 Hz–4 kHz の中低域へ **+3.7〜4.9 dB** 跳ね返っていたのです。ノイズシェイピングを完全に捨てて平坦（Flat）にした瞬間、音は澄み渡り、WavPack Hybrid を上回り始めました。
3. **第 3 世代 — 軽量候補ランカー（2,500 パラメータ）**：候補絞り込みだけ任せてみましたが、未知の楽曲では 2 行の解析式と計測回数が変わらず、平均 SNR は `-0.007 dB` 低下。ここでメイン経路からニューラルネットを完全撤去しました。
4. **最終形 — FlatFLAC v1.0（0 パラメータ、C + Rust）**：決定論的な整数格子、整数 Mid-Side、フレームキャッシュ、曲全体のラグランジュ配分、そしてピアノ曲の境界劣化を救った**近無損失低シフト補救**（ベートーヴェン《悲愴》440k で `51.86 dB → 75.25 dB`！）。GPU 不要・CPU のみで **20–26 倍速** で動作します。

---

## ベンチマーク結果とグラフ

### 1. 未知マスター 6 曲 BD-Rate（負の値ほど FlatFLAC が省容量）

| 比較対象 | 0–20 kHz 帯域内 | 全帯域 SNR | SegSNR | P10 | P01 | HF LSD (4–20k) |
|---|---:|---:|---:|---:|---:|---:|
| **24-bit vs WavPack Hybrid** | **−16.78%** | **−16.02%** | **−3.63%** | **−18.09%** | **−17.54%** | +18.25% |
| **16-bit vs WavPack Hybrid** | **−15.73%** | **−15.16%** | **−3.05%** | **−16.77%** | **−19.44%** | +16.79% |
| **24-bit vs lossyWAV + FLAC -8** | **−30.23%** | **−29.21%** | **−16.27%** | **−31.91%** | **−33.20%** | +4.95% |
| **16-bit vs lossyWAV + FLAC -8** | **−30.01%** | **−29.39%** | **−6.42%** | **−32.18%** | **−36.26%** | +6.85% |

<p align="center">
  <img src="docs/assets/rd_ib.png" alt="未知 6 曲のレート歪み曲線" width="92%" />
</p>

<p align="center">
  <img src="docs/assets/allocation.png" alt="曲全体配分と区間固定の比較" width="88%" />
</p>

<p align="center">
  <img src="docs/assets/ms.png" alt="整数 Mid-Side アブレーション" width="88%" />
</p>

**弱点の開示（HF LSD）**：WavPack に対する `+18%` の HF LSD 差の **95.84%** は、原音レベルが **−80 dB 未満の 12–20 kHz 極小帯域** に集中しています（平坦な白雑音が対数比を押し上げる現象です）。

<p align="center">
  <img src="docs/assets/joint.png" alt="HF LSD 差の二次元寄与マップ" width="84%" />
</p>

---

## プライベート音源 22 曲の CLI 実測サマリー

実際の J-POP・ロック・ボカロ・音ゲー曲・交響曲・クラシックピアノ **22 曲**で `flatflac.exe`（`v1.0.0`）を検証しました（一時ファイルは計測後即削除、プライベート音源はリポジトリに含まれません）。全 22 曲の明細は [benchmarks/private_benchmark.csv](benchmarks/private_benchmark.csv) をご覧ください。

- **`--bitrate 440`**：22/22 曲すべて `flac -t` 合格、新規クリッピング 0、中央値速度 **`22.0×` リアルタイム**。
- **`--auto balanced` (55 dB)**：22/22 曲すべて **`55.00–55.08 dB`** に着地し、平均 **`459.4 kbps`**（原音平均 `1,448 kbps` から約 **68% 削減**）。ピアノ独奏では `253 kbps`、高密度 24-bit/48 kHz 楽曲では `630 kbps` まで自動調整されました。

---

## 制限事項とライセンス

- 128–256 kbps 帯の配信用途で FLAC 互換が不要な場合は Opus が最適です。FlatFLAC は **400–600 kbps 帯の標準 FLAC 互換・高波形忠実度** を狙っています。
- `v1.0.0` はステレオ 16/24-bit、44.1/48 kHz の WAV/FLAC のみ対応しています。
- ソースコードは [MIT License](LICENSE) です。公開 ABX 音源は EBU SQAM テスト素材を使用しています。
