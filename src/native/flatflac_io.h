#pragma once
/* FlatFLAC Native C11 I/O, Metadata, RFC 1321 MD5, Verification, and Anti-Recompression Header */
#include <stdint.h>
#include <stddef.h>

#ifdef _WIN32
#include <windows.h>
#endif

typedef struct {
    uint8_t type;   /* 0=STREAMINFO, 2=APP, 3=SEEKTABLE, 4=VORBIS_COMMENT, 5=CUESHEET, 6=PICTURE */
    uint8_t *data;
    uint32_t len;
} FlacMetaBlock;

typedef struct {
    FlacMetaBlock *blocks;
    int count;
    int cap;
} FlacMetaList;

typedef struct {
    int32_t *pcm;        /* interleaved [frames * channels], right-aligned signed 16 or 24 bit */
    int32_t frames;
    int32_t sample_rate;
    int32_t bits;        /* 16 or 24 */
    int32_t channels;    /* 1 or 2 */
    int64_t orig_bytes;
    int is_flac_source;
    uint8_t *raw_flac_stdin; /* non-NULL only if stdin was FLAC (for --keep-smaller) */
    size_t raw_flac_stdin_len;
    FlacMetaList meta;
} AudioInput;

typedef struct {
    int ok;
    int md5_ok;
    int exact;
    double snr_db;
    double seg_snr_db;
    double p01_db;
    double p10_db;
    double worst512_db;
    double weighted_d;
    int new_clips;
    int t_viol_samples;
    double audit_ms;
} DecodeAudit;

/* Fast AVX2+FMA3 single-pass PCM distortion + T_ijh hard-bound analyzer (< 15 ms per full song!) */
void ff_audit_pcm_avx2(
    const int32_t *orig_pcm,
    const int32_t *dec_pcm,
    int32_t frames,
    int32_t channels,
    int32_t bits,
    int workers,
    DecodeAudit *out
);

/* Initialize libFLAC decoder+encoder symbols from libFLAC.dll / libFLAC.so */
int ff_io_init_libflac(const char *dll_path);

void ff_meta_free(FlacMetaList *m);
void ff_audio_free(AudioInput *a);

/* Read 16/24-bit mono/stereo 44.1/48/96 kHz WAV / AIFF / FLAC from UTF-8 path (or "-" for stdin).
 * Returns 0 on success, 2 on unsupported/bad format, 4 on I/O error. Writes error details to err_buf. */
int ff_read_audio(const char *utf8_path, AudioInput *out, char *err_buf, size_t err_cap);

/* Anti-recompression guard (tags + first 32 active 2048-sample frames with variable wasted_bits > 0).
 * Returns 1 if triggered (message written to warn_buf), 0 if clean. */
int ff_detect_recompression(const AudioInput *in, char *warn_buf, size_t warn_cap);

/* RFC 1321 MD5 over interleaved right-aligned 16/24-bit PCM */
void ff_md5_bytes(const uint8_t *data, size_t size, uint8_t out[16]);
void ff_md5_pcm(const int32_t *pcm, int32_t frames, int32_t channels, int32_t bits, uint8_t out16[16]);

/* Build RFC 9639 SEEKTABLE payload for variable-blocksize frames (~1.0s interval) */
uint8_t *ff_build_seektable(
    const int32_t *frame_lens,
    const int32_t *frame_samples,
    int n_frames,
    int32_t fs,
    size_t *out_len
);

/* Splice preserved metadata blocks + ENCODER / ENCODER_ORIG tag + rebuilt SEEKTABLE into encoded FLAC.
 * Returns heap-allocated final FLAC buffer (caller frees), sets *out_len. */
uint8_t *ff_inject_metadata(
    const uint8_t *enc_flac,
    size_t enc_len,
    const FlacMetaList *src_meta,
    int copy_metadata,
    const char *encoder_tag,
    const uint8_t *seektable_payload,
    size_t seektable_len,
    size_t *out_len
);

/* In-process libFLAC stream decoder verification (checks CRC-8/CRC-16, MD5, exact PCM SNR/P01/P10/clips) */
int ff_verify_and_score_flac(
    const uint8_t *flac_buf,
    size_t flac_len,
    const int32_t *orig_pcm,
    int32_t frames,
    int32_t channels,
    int32_t bits,
    int workers,
    DecodeAudit *out
);

/* Atomic file write (UTF-8 path, Windows UTF-16 \\?\ long path, Ctrl+C tmp cleanup registry) */
int ff_write_file_atomic(const char *utf8_path, const uint8_t *data, size_t len, int overwrite, char *err_buf, size_t err_cap);
int ff_read_whole_file(const char *utf8_path, uint8_t **out_buf, size_t *out_len);
int ff_file_exists(const char *utf8_path);
int ff_is_directory(const char *utf8_path);
int ff_same_file(const char *path_a, const char *path_b);
int ff_ensure_parent_dir(const char *utf8_path);
void ff_cleanup_registered_tmps(void);
void ff_install_signal_handlers(void);
int ff_is_aborted(void);
double ff_now_sec(void);

int decode_flac_mem(const uint8_t *, size_t, AudioInput *, char *, size_t);
void ff_rollback_file(const char *path);
int ff_lossless_pcm(const AudioInput *, uint8_t **, size_t *);
int ff_lossless_pcm_with_seek(const AudioInput *a, uint8_t **out, size_t *size, uint8_t **out_st, size_t *out_st_len);
