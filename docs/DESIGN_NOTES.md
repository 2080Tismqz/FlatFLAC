# FlatFLAC Design Notes & Ablations

This document records the architecture rationale, ablation plots, and negative neural experiments behind FlatFLAC v1.0.0.

## 1. Why Zero Neural Parameters?

FlatFLAC started as a learned preprocessing project before converging on deterministic integer math. Three neural iterations were trained and benchmarked against analytical baselines before being removed from the production path:

| Generation | Model / Parameters | Objective | Measured Outcome |
|---|---|---|---|
| Gen 1 | Unrolled PGD waveform network (~100k params) | Learned PCM perturbation for smaller Rice residuals | Outperformed by analytical $2^s$ lattice quantization at equal rate. |
| Gen 2 | Causal Bark psychoacoustic noise shaper (5,649 params) | Maximize Bark NMR by pushing quantization noise above 16 kHz | Triggered the **Bode waterbed effect**: suppressing inaudible 16–20 kHz noise added **+3.7 to +4.9 dB** error into 20 Hz–4 kHz and was immediately audible in blind AB tests. Removing all in-band noise shaping ("flat" quantization) improved both subjective clarity and objective SNR vs. WavPack Hybrid. |
| Gen 3 | Lightweight candidate ranker MLP (2,500 params) | Shortlist lattice shift candidates to reduce `libFLAC` passes | On unseen multi-genre tracks, required the same ~11 `libFLAC` metering passes as a 2-line analytical window while losing `−0.007 dB` mean SNR (`−0.44 dB` on solo piano). |
| **v1.0** | **Deterministic C + Rust (0 params)** | Exact $2^s$ lattice (L/R + integer Mid-Side), real `libFLAC -8` metering, whole-track Lagrangian allocation + near-lossless rescue | Zero GPU/PyTorch dependency, deterministic across platforms (`max_abs_diff = 0` Windows vs. Debian), median `22.0× RT` CPU throughput. |

## 2. Integer Mid-Side Lifting & Power Exponent $\alpha$

Adding exact integer Mid-Side lattice candidates (`odd k`) improves P10 and in-band SNR across 18 public EBU SQAM and Hi-Res recordings without introducing feedback phase smearing or overflow (frames where lifting would overflow fall back to L/R):

<p align="center">
  <img src="assets/ms.png" alt="Mid-Side integer lattice ablation across 18 public recordings" width="88%" />
</p>

The whole-track Lagrangian distortion weight uses power exponent $\alpha = 0.8$ to balance global full-band SNR against quiet-passage tail protection (P10 / P01):

<p align="center">
  <img src="assets/alpha.png" alt="Power weight exponent alpha sweep" width="88%" />
</p>

## 3. Near-Lossless Low-Shift Rescue

When a wide-dynamic recording (e.g., solo classical piano) causes the heuristic candidate window to collapse near zero shift, FlatFLAC runs a single additional low-shift (`k = 2`) pass and accepts it only if total file bytes remain within budget and both global MSE and P01 tail SNR improve. On Maurizio Pollini's *Beethoven Piano Sonata No. 8 (Pathétique, Mvt. 1)* at `--bitrate 440`, this raises full-band SNR from `51.86 dB` to **`75.25 dB`**.

## 4. HF LSD Weak-Spot Decomposition

Relative to WavPack Hybrid (`-h -x --use-dns`), FlatFLAC shows a `+16.79%` to `+18.25%` BD-Rate disadvantage on 4–20 kHz Log-Spectral Distance (HF LSD). Bin-by-bin signed decomposition shows **95.84%** of the net gap originates in **12–20 kHz bins where the reference signal is below −80 dB**: flat quantization noise raises log-ratio distance in near-silent high-frequency troughs even when total 16–20 kHz error energy is comparable or lower.

<p align="center">
  <img src="assets/joint.png" alt="2D signed contribution to HF LSD gap vs WavPack" width="84%" />
</p>

## 5. Comparison Against FSLAC (Public Panel)

Across valid matched-rate pairs on public EBU SQAM and Hi-Res recordings where official `fslac` passes `flac -t`, FlatFLAC provides consistent P10 tail-SNR gains:

<p align="center">
  <img src="assets/fslac.png" alt="FlatFLAC vs FSLAC on public recordings" width="88%" />
</p>

## 6. Why FlatFLAC Does Not Port to Standard ALAC

A natural question is whether FlatFLAC's zero-decoder-change preprocessing can be adapted to **Apple Lossless (ALAC / `.m4a`)**. Both bitstream inspection (`ALACDecoder.cpp`) and empirical tests with standard `ffmpeg -c:a alac` show this is blocked by a structural difference in the ALAC specification:

1. **No per-subframe `wasted_bits` bit-shift**: FLAC allows each subframe to store `wasted_bits = s` in its header, right-shifting every sample on a `2^s` lattice before LPC + Rice coding (~88–96 kbps saved per shift with a flat noise spectrum). In ALAC's bitstream, the 2-bit packet header field `bytesShifted` does **not** discard trailing zeros—it writes `bytesShifted` raw, uncompressed LSB bytes per sample into `shiftBuffer` (a fixed 768 kbps tax on 24-bit/48 kHz even when all 8 LSBs are zero). 16-bit ALAC has no per-frame bit-shift or gain field at all.
2. **Kolmogorov–Szegő entropy-rate floor**: Without a native bit-shifter, adding flat quantization noise increases LPC residual variance and makes ALAC files **larger**. Reducing ALAC bitrate requires attenuating signal spectral power (reverse water-filling), which cannot reach FlatFLAC's bitrate range without severe SNR collapse.

Empirical 10 s measurements with standard `ffmpeg -c:a alac` (24-bit input tested both in native 24-bit ALAC and after dropping to a 16-bit ALAC container):

| Preprocessing (100% Standard ALAC Decode) | 16-bit/44.1 kHz Violin (ALAC `738.9 kbps`) | 24-bit/48 kHz Pop (ALAC `1,508.9 kbps`) | FlatFLAC (~55 dB SNR) |
|---|---|---|---|
| **Direct `2^s` integer lattice** | `57.9 dB` → `758.0 kbps` (**+2.6% larger**); `33.9 dB` → `827.6 kbps` (**+12.0% larger**) | 24-bit container: `1,508.9 → 1,514.2 kbps` (**0% saved**); 16-bit container: `740.9 → 746.2 kbps` (**larger**) | `383.0` / `511.3 kbps` |
| **Closed-loop LPC residual deadzone** | `58.4 dB` → `736.6 kbps` (**−0.3%**); larger `τ` increases to `744 kbps` | 16-bit container (`740.9 kbps`, `84.1 dB`) + deadzone `54.8 dB` → `724.7 kbps` (**−2.2%** beyond 16-bit drop) | — |
| **STFT reverse water-filling (Wiener shrinkage)** | `55.2 dB` → `686.2 kbps` (**−7.1%**); `563.3 kbps` drops to **`27.7 dB`** SNR | 16-bit container + water-filling `58.0 dB` → `675.5 kbps`; `482.1 kbps` drops to **`28.0 dB`** SNR | — |

**Conclusion:** For standard ALAC playback, the only non-coloration gain is dropping 24-bit sources to standard 16-bit ALAC (~51% smaller, ~84 dB SNR, eliminating the raw 8-bit `extra_bits` payload). FlatFLAC's 44%–79% whole-track compression at 55 dB SNR relies specifically on FLAC's native `wasted_bits` and Mid-Side subframe coding and will not be ported to ALAC.

## 7. v1.3.0 Architecture Upgrade: Multi-Blocksize DAG, $T_{ijh}$-Hard LPC-CD & Pure-C11 Engine

Building on v1.0–v1.1's fixed-2048 integer lattice baseline, v1.3.0 introduces four strictly RFC 9639-compliant upgrades while removing Python and Rust from the encoding runtime:

1. **Multi-Blocksize Shortest-Path DAG (`256..4608`)**: Replaces fixed-2048 framing with shortest-path DP over `512`-grid subblocks (`256..4608`, Streamable Subset compliant), allowing long `4608` frames on stationary passages and short `256..1024` frames on sharp transients.
2. **Joint Apodization Polish + $T_{ijh}$-Hard AVX2+FMA3 LPC-CD**: Combines multi-window `libFLAC -8` framing with bounded coordinate descent in the LPC prediction residual domain, strictly enforcing per-512-subblock sample tolerance $T_{ijh}$ (`0` violations) and `0` new full-scale clips.
3. **Native Multi-Blocksize Vulkan 1.1 SPIR-V + Forward-Backward Margin Pruning**: A new `DEVICE_LOCAL` Vulkan 1.1 compute shader (`dag_rd_vk.comp`, subgroup reductions, LPC-10 + FIXED-2/3 + exact zigzag Rice parameter) screens all multi-phase `(blocksize, k)` candidates at `~345× RT` (`0.41%–0.65%` median byte error); `< 2 ms` forward-backward Lagrangian margin pruning discards dominated edges before CPU `libFLAC -8` metering.
4. **Fixed-2048 Compatibility Mode (`--compat`)**: Restricts the DAG to fixed `2048` blocks with `blocking_strategy = 0` (`min_blocksize == max_blocksize == 2048`) and sequential UTF-8 frame numbers for legacy car audio and hardware DAPs, running at **`45–95× RT`** while still beating v1.1/v1.2 (`−0.16%` to `−0.45%` BD-Rate).

Across the 6 locked unseen masters, v1.3.0 beats v1.1/v1.2 unanimously on **6/6 metrics** (`−1.02%` to `−1.31%` 24-bit BD-Rate; `−0.75%` to `−1.20%` 16-bit BD-Rate, including HF LSD) and lifts whole-track SNR on the 24-bit/48 kHz vocal track at 440 kbps from `52.59 dB` to **`53.67 dB` (+1.08 dB)**.

<p align="center">
  <img src="assets/v130_upgrade.png" alt="FlatFLAC v1.3.0 compression gain over v1.1/v1.2 and throughput progression" width="90%" />
</p>


