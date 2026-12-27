#pragma once
/* FlatFLAC Native C11 Track A Engine Header (CPU AVX2 + Vulkan 1.1 SPIR-V + OpenCL) */
#include <stdint.h>
#include <stddef.h>

typedef enum {
    FF_BACKEND_AUTO = 0,
    FF_BACKEND_CPU = 1,
    FF_BACKEND_VULKAN = 2,
    FF_BACKEND_OPENCL = 3
} FfBackend;

typedef struct {
    int mode;              /* 0 = bitrate (budget_bytes), 2 = snr (target_snr_db) */
    int64_t budget_bytes;  /* used when mode == 0 or max_bitrate cap */
    int64_t max_bytes;     /* > 0 caps mode == 2 (SNR + --max-bitrate) */
    double target_snr_db;  /* used when mode == 2 */
    FfBackend backend;
    int device_index;
    int workers;
    int use_joint;
    int use_lpc_cd;
    int equal_screen;      /* wider pilot neighborhood for rate comparisons */
    int compat_fixed;      /* 1 = strict fixed-blocksize (2048, blocking_strategy=0) compatibility mode */
} FfEncodeOpts;

typedef struct {
    uint8_t *flac_buf;       /* raw assembled RFC 9639 FLAC bytes (caller frees) */
    size_t flac_len;
    int32_t *frame_lens;     /* per-frame reframed byte lengths (for SEEKTABLE, caller frees) */
    int32_t *frame_samples;  /* per-frame sample counts (caller frees) */
    int n_frames;
    int is_lossless;
    int capped_by_max_bitrate;
    char backend_used[128];
    double seconds;
    double gpu_s;
    double cd_s;
    int cd_used;
    int64_t repair_excess_bytes; /* first measured overrun before final packet swaps */
} FfEncodeResult;

/* Initialize global persistent GPU context (Vulkan 1.1 / OpenCL) once per process (amortized across batch!) */
void ff_engine_global_init(const char *libflac_dll_path);
void ff_engine_global_shutdown(void);
void ff_list_devices_json(char *out_buf, size_t cap);

/* Encode stereo/mono 16/24-bit 44.1/48/96 kHz PCM using Track A Shortest-Path DAG + Joint + T-hard LPC-CD!
 * Returns 0 on success, non-zero on error. */
int ff_encode_trackA(
    const int32_t *pcm,
    int32_t n_samples,
    int32_t fs,
    int32_t channels,
    int32_t bits,
    const FfEncodeOpts *opts,
    FfEncodeResult *res,
    char *err_buf,
    size_t err_cap
);

void ff_encode_result_free(FfEncodeResult *res);
