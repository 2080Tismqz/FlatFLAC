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
