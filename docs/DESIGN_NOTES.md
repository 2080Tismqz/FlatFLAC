# FlatFLAC Design Notes & Ablations

**English** | [简体中文](DESIGN_NOTES.zh-CN.md)

This document records the architecture rationale, ablation plots, negative experiments, and `v1.0 → v1.5` engineering/research findings behind FlatFLAC.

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

## 8. v1.2 → v1.5 Exploration: Parity Alignment, v1.4 Budget Hardening & Diminishing Returns

Subsequent engineering audits and controlled ablations across `v1.2` through `v1.4.0` (and `v1.5` experimental branches) evaluated **18 public 12-s excerpts** (12 EBU SQAM 16b/44.1k, 2 Open Goldberg 24b/96k, 4 Live Music Archive 24b/96k) and **10 held-out full-length public tracks** (40.2 min total: 5 uncompressed 16b/44.1k MUSDB18-HQ mixtures + 5 Live 24/96 concert tracks). Five key engineering conclusions emerged:

### 8.1 Why Checkerboard Quantization (`qD2`) Works: FLAC Mid/Side Parity Alignment

Earlier versions observed empirically that adding odd-index sum/difference candidates improved bitrate, but did not isolate *why*. Controlled experiments pinpointed the mechanism directly to RFC 9639 stereo subframe syntax:

- **Square grid (`qZ^2`, `q = 2^s`, `s >= 1`) conflicts with FLAC Mid/Side:** Rounding `L` and `R` independently gives `S_hat = 2^s(u_L - u_R)` (`s` guaranteed trailing zeros) and `M_hat = 2^(s-1)(u_L + u_R)` (only `s-1` guaranteed zeros). After stripping those zeros via `wasted_bits`, the shifted integers `u_L + u_R` and `u_L - u_R` still have **identical least significant bits** at every sample. On high-resolution correlated Gaussian noise, this shared parity costs **`+1.01 bits/pair`** in standalone M/S subframes and suppresses M/S usage in full encoding to just **3.3%** of frames (`850/856` sample-exact).
- **Checkerboard (`qD2`) restores unconstrained Mid/Side:** Rounding sum and difference (`m = round((L+R)/(2q))`, `d = round((L-R)/(2q))`, `(L_hat, R_hat) = q(m+d, m-d)`) guarantees `s` zeros in `M` and `s+1` zeros in `S` (`2s+1` total, matching half point density) and shifts into unconstrained integers `(m, d)`.
- **Controlled disentanglement (fixed PCM & end-to-end):**
  - Holding quantized PCM fixed across all **6,486 frames** of the 18 excerpts, adding M/S to `{L/R, L/S, S/R}` wins on **0 / 6,486 frames** (`0.00 bits/pair`) on `qZ^2`, versus **5,480 / 6,486 frames** (`84.5%` pooled; `78.9%` excerpt-equal mean) on `qD2`, cutting mean best payload from `4.82` to `4.60 bits/pair` (**−0.22 bits/pair**).
  - End-to-end (`v1.4.0`, [public_internal_v140.csv](../benchmarks/public_internal_v140.csv)), adding `qD2` reduces weighted-distortion BD-Rate by **−0.86%** on both the 18 excerpts (`18/18`) and 10 full-length tracks (`10/10`), raising M/S frame share from **3.3% → 42.2%** (any side mode `22.4% → 57.6%`). Turning off all side modes on odd grids completely eliminates the saving (`+0.09%` excerpts, `+0.00%` full-length tracks), and equal-density dual-orientation rectangles (`qZ x 2qZ`) yield only `−0.02%`.

### 8.2 Exact Half-LSB Midpoint vs. Full Conditional Diamond CD (Why v1.4 Keeps the Inscribed Box)

In `v1.4.0`, odd-grid LPC coordinate descent was tightened so the stereo midpoint `(L+R)/2` preserves its exact `0.5` LSB component when `L+R` is odd, using the inscribed box `|q*m - mu| <= T_g/2` and `|2q*d - delta| <= T_g` (`T_g = min(T_gL, T_gR)`). Because baseline checkerboard rounding has errors at most `q/2` and `q <= T_g`, an admissible integer lattice point is guaranteed to exist (zero empty intervals; samples at PCM rails stay fixed).

We also built and benchmarked an experimental `v1.5` branch (`--diamond-cd`) expanding that inscribed box to the full conditional channelwise `L_inf` diamond while refitting LPC coefficients each sweep:
- **Outcome (diminishing returns):** Weighted BD-Rate changed by only **`+0.0054%`** on the 18 excerpts (`+0.0061%` fixed-block) and **`+0.0015%`** on the 10 full-length tracks (`< 0.01%`), while reducing median speed to **`0.939×`** (`0.868×–1.043×`). Production `v1.4.0` therefore keeps the simpler, faster inscribed box.

### 8.3 Post-Refinement Core Byte Budget, Greedy Repair & Non-Monotone SNR Search

- **Strict core-stream budget (`v1.4.0`):** Because six-window upgrade and LPC-CD can slightly alter final FLAC packet sizes, `v1.4.0` re-measures all selected frames before writing and repairs any over-budget core stream (`42 B` header + audio frames) via greedy leaf downgrades minimizing `Delta D_w / min(s, b)` (capping credited savings `s` at the remaining deficit `b`). Result: **`0/72`** excerpt and **`0/40`** full-length core overruns (metadata and `SEEKTABLE` remain outside the core ceiling; core vs. file BD-Rate differs by `< 0.0015` percentage points).
- **Primal–dual gap & non-monotone SNR handling:** On frozen graphs across 72 primary excerpt runs, the Lagrangian primal–dual gap had median **`0.204%`** (95th **`2.59%`**, max **`8.45%`**). Because unweighted track error `E(lambda)` is not strictly monotone along the `alpha = 0.8` weighted frontier (observed on `7/18` excerpts), the SNR solver initializes from lossless and tracks the lowest-bitrate feasible incumbent, meeting `55.00 dB` on **`18/18`** excerpts (median `+0.00014 dB`, max `+0.039 dB`).

### 8.4 Short Excerpt vs. Full-Length Scaling & Screening Width (`±1` vs. `±3`)

Comparing cumulative BD-Rate gains over a fixed-2048 square-grid baseline ([public_internal_v140.csv](../benchmarks/public_internal_v140.csv)):

| Cumulative Step vs. Fixed-2048 Square Grid | 18 Excerpts (12 s) Wt. / IB | 10 Full-Length Tracks (3–5 min) Wt. / IB |
|---|---|---|
| Checkerboard (`qD2`), all side modes off | `+0.09%` / `+0.15%` | `+0.00%` / `−0.00%` |
| **Checkerboard (`qD2`)** | **−0.86%** / **−0.80%** | **−0.86%** / **−0.87%** |
| `+` variable block sizes (`512..4608`) | `−2.45%` / `−1.52%` | `−1.60%` / `−1.43%` |
| `+` six-window search | `−2.87%` / `−1.99%` | `−1.61%` / `−1.43%` |
| `+` residual refinement (full, `±3`) | **−3.11%** / **−2.27%** | **−1.67%** / **−1.49%** |
| Fixed-2048 `--compat` (full) | `−1.59%` / `−1.62%` | `−0.93%` / `−0.93%` |

- **Practical takeaway:** On real full-length tracks, **checkerboard (`−0.86%`) + variable blocks (`−0.74%`)** account for nearly the entire compression gain (`−1.60%` of `−1.67%`). Furthermore, default fast `±1` candidate screening matches wider `±3` (`--equal-screen`) within **`0.01%`** on full-length tracks while running **`2.3×` faster** (`23.7×` vs. `10.4× RT` median on a 6-core Xeon E-2176M).

### 8.5 Unshaped vs. Shaped Peer Comparison & Power-Weighting Trade-Offs

To separate whole-file allocation from psychoacoustic noise shaping, `v1.4.0` was benchmarked against both **unshaped** (`-s0`, `-s o`) and **shaped** WavPack Hybrid and lossyWAV + FLAC -8 across all 18 excerpts and 10 full-length public tracks ([public_external_v140.csv](../benchmarks/public_external_v140.csv)):

<p align="center">
  <img src="assets/benchmarks_v140.png" alt="FlatFLAC v1.4.0 MUSDB18-HQ rate-distortion and local 4.5-s SNR profile" width="94%" />
</p>

- Against unshaped peers, FlatFLAC reduces weighted-distortion bitrate by `7.29%-22.69%` and quiet-passage P10 bitrate by `10.47%-26.18%`.
- On live 24-bit/96 kHz concert tracks with quiet ambience and speech, power weighting (`alpha = 0.8`) shifts bits to quiet sections (`-12.65%` to `-18.36%` P10) at `+0.68%` / `+4.05%` unweighted IB bitrate vs. WavPack. On 12 SQAM clips at 60% budget, 99.4% of the net 4-20 kHz LSD difference vs. shaped WavPack resides in bins below `-80 dBFS`; PEAQ Basic saturates at `0.000` clipped ODG on `10/12` clips.

---

## 9. v1.4.1: Mono Rail Certification & Reversible DualStream (`.flatflacc`)

### 9.1 Mono Full-Range Rail & $T_{ijh}$ Certification
In `v1.4.0`, mono quantization used a signed right shift and an approximate per-subblock peak check. On full-range mono signals near `-2^(b-1)`, interior samples could round onto the negative rail (new clips) or step inward by `step - 1 > T_sub`. `v1.4.1` replaces this with exact floor division (`ff_floor_div_pow2`) and per-sample shift-cap certification (`s_cap[f]`) checking `|q - v| <= T_sub`, signed range, and zero new clips (`24/24` stress pass across 16/24-bit and 44.1/48/96 kHz; stereo output matches `v1.4.0` byte-for-byte).

### 9.2 DualStream (`.flatflacc`) Residual Codec & Overhead Analysis
When `--dualstream` is enabled (off by default), the main `.flac` stream stays byte-identical and signed integer residuals $E = X - Y$ are stored in a 140-byte-header `FFDS` v1 sidecar ([DUALSTREAM_FORMAT.md](DUALSTREAM_FORMAT.md)):

- **PCM-bound integrity:** Pairing binds to decoded PCM via SHA-256 (`base_pcm_id`, `orig_pcm_id`), RFC 1321 MD5 (`base_pcm_md5`, `orig_pcm_md5`), and header/payload CRC-32. Any mismatch, truncation, trailing byte, or `int64` signed-rail overflow (`Y + E` out of range, no saturation) fails verification/restore; editing tags or cover art on main `.flac` stays valid.
- **Residual coding (256-frame blocks):**
  1. **Per-block `wasted_bits` (`tz`) stripping:** Removes trailing zero bits in 16-in-24 / 20-in-24 masters (for example, reducing a 16-in-24 track's `.flatflacc` from `48.97 MB` / `+75.7%` to `19.86 MB` / `+0.76%` pair overhead vs. source lossless FLAC).
  2. **Range-tight Truncated Binary (`[min_v .. max_v]`):** Uniform quantization error $E \in [-q/2,\, +q/2]$ has $q + 1$ values; fixed-width ZigZag wastes ~1 bit/sample on the single `+q/2` boundary value. Phased-in binary removes that extra bit.
  3. **Rotated $qD_2$ stereo M/S parity bijection:** On odd checkerboard frames, $(E_L, E_R)$ lies in the rotated diamond $|E_L| + |E_R| \le q$. Mapping $(e_m, e_{s,h}) = (l_s + r_s,\; (l_s - r_s - (e_m \bmod 2))/2)$ aligns the diamond to the axes without parity redundancy; each stereo block picks the smaller of independent L/R vs. rotated M/S.
- **Two-stage overhead:** Across 6 full-length 44.1k/16b-96k/24b tracks at `--snr 55`, the residual codec beats `flac -5(E)` directly on `E` (`19.52` vs. `19.85 MB` on acoustic 16b; `62.58` vs. `62.94 MB` on 96k/24b). Pair size vs. lossless `FLAC -8` is `+0.76%` (16-in-24), `+2.3%-4.0%` (typical 44.1k/48k), and `+9.8%-13.9%` (quiet acoustic / low-passed 96k/24b, where independent-main quantization noise slightly lowers LPC predictability relative to coupled-state WavPack Hybrid `.wv+.wvc`, while keeping standard FLAC decoding).
- **Decode and restore speed (6 alternating rounds):** Standalone main `.flac` decode matches `1.4.0` (`252-705x RT`); verified restore runs at `61-176x RT` to WAV and `30-94x RT` to lossless FLAC (with inherited tags/cover art and rebuilt `SEEKTABLE`).




