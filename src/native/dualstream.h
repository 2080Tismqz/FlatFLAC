/* FlatFLAC 1.4.1 DualStream (.flatflacc) reversible correction sidecar format.
 *
 * Container layout (all multi-byte integers little-endian):
 *   [0..3]     magic[4]       = "FFDS"
 *   [4..5]     version        = 1 (uint16)
 *   [6..7]     header_bytes   = 140 (uint16)
 *   [8..11]    flags          = uint32 (bit 0 = all-zero lossless residual; others reserved 0)
 *   [12..15]   sample_rate    = uint32
 *   [16]       bits           = uint8 (16 or 24)
 *   [17]       channels       = uint8 (1 or 2)
 *   [18..19]   block_frames   = uint16 (default 256, valid [16..4096])
 *   [20..27]   total_frames   = uint64
 *   [28..35]   payload_bytes  = uint64 (exact byte length after header; no trailing bytes)
 *   [36..67]   base_pcm_id    = SHA-256("FFPC" | 1 | sr | bits | ch | frames | packed_Y)
 *   [68..99]   orig_pcm_id    = SHA-256("FFPC" | 1 | sr | bits | ch | frames | packed_X)
 *   [100..115] base_pcm_md5   = RFC 1321 MD5 of interleaved packed_Y (FLAC STREAMINFO MD5)
 *   [116..131] orig_pcm_md5   = RFC 1321 MD5 of interleaved packed_X (FLAC STREAMINFO MD5)
 *   [132..135] payload_crc32  = IEEE CRC-32 of payload[0..payload_bytes-1]
 *   [136..139] header_crc32   = IEEE CRC-32 of header[0..135]
 *
 * Payload layout:
 *   For each block b in [0..n_blocks-1] (bn = min(block_frames, total_frames - b*block_frames)):
 *     If channels == 2, 1-byte stereo block mode sbh:
 *       0x00              : Stereo zero block (0 bytes; both channels = 0)
 *       0x01              : Independent L/R (subblock L, subblock R)
 *       (tz << 2) | 0x02  : Rotated qD_2 M/S parity bijection after >> tz (tz in [0..bits-1]):
 *                           em = ls + rs, es_h = (ls - rs - (em & 1)) >> 1 (subblock em, subblock es_h)
 *     Each channel sub-block starts with 1-byte header bh (mode = bh >> 6, param = bh & 0x3F):
 *       0x00              : Mode 0 — Zero sub-block (0 payload bytes; all bn values = 0)
 *       0x40 | tz         : Mode 1 — Range-tight Truncated Binary after >> tz (tz in [0..bits-1]),
 *                           followed by ZigZag varint(min_v), uvarint(max_v - min_v), and LSB-first codes
 *       0x80 | k          : Mode 2 — Golomb-Rice on ZigZag (tz = 0, k in [0..bits+1])
 *       0xC0 | k          : Mode 3 — Shifted Golomb-Rice: 1-byte tz in [1..bits-1] + Rice(k in [0..bits+1])
 *     Bit packing is LSB-first; unused trailing bits in the final byte of a sub-block MUST be 0.
 *   Exact reconstruction in int64: X'[i] = Y[i] + E[i], strictly checked against [-2^(b-1), 2^(b-1)-1].
 */
#ifndef FLATFLAC_DUALSTREAM_H
#define FLATFLAC_DUALSTREAM_H

#include "flatflac_io.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FFDS_MAGIC        "FFDS"
#define FFDS_VERSION      1u
#define FFDS_HEADER_BYTES 140u
#define FFDS_BLOCK_FRAMES 256u
#define FFDS_FLAG_ZERO    1u
#define FFDS_EXT          ".flatflacc"

/* Standardized DualStream error codes */
typedef enum {
    FFDS_OK = 0,
    FFDS_ERR_ARG = 2,
    FFDS_ERR_MAGIC = 10,
    FFDS_ERR_VERSION = 11,
    FFDS_ERR_HEADER_CRC = 12,
    FFDS_ERR_PAYLOAD_CRC = 13,
    FFDS_ERR_TRUNCATED = 14,
    FFDS_ERR_TRAILING = 15,
    FFDS_ERR_FORMAT = 16,
    FFDS_ERR_BASE_MISMATCH = 17,
    FFDS_ERR_ORIG_MISMATCH = 18,
    FFDS_ERR_RANGE = 19,
    FFDS_ERR_DECODE = 20,
    FFDS_ERR_OOM = 21,
    FFDS_ERR_IO = 22
} FfdsError;

typedef struct {
    uint16_t version;
    uint16_t header_bytes;
    uint32_t flags;
    uint32_t sample_rate;
    uint8_t  bits;
    uint8_t  channels;
    uint16_t block_frames;
    uint64_t total_frames;
    uint64_t payload_bytes;
    uint8_t  base_pcm_id[32];
    uint8_t  orig_pcm_id[32];
    uint8_t  base_pcm_md5[16];
    uint8_t  orig_pcm_md5[16];
    uint32_t payload_crc32;
    uint32_t header_crc32;
} FfdsHeader;

typedef struct {
    int ok;
    int error_code;
    int is_zero_residual;
    int base_match;
    int orig_match;
    int base_md5_match;
    int orig_md5_match;
    int32_t max_abs_err;
    uint64_t total_frames;
    size_t corr_bytes;
    uint8_t base_pcm_md5[16];
    uint8_t orig_pcm_md5[16];
    char base_pcm_id_hex[65];
    char orig_pcm_id_hex[65];
    char base_pcm_md5_hex[33];
    char orig_pcm_md5_hex[33];
    char error_msg[256];
} FfdsVerifyResult;

/* Compute FFPC PCM identity SHA-256 (matches preflight.py pcm_id exactly). */
void ffds_pcm_id(const int32_t *pcm, int32_t frames, int32_t sr, int32_t bits, int32_t ch, uint8_t out32[32]);
void ffds_hex32(const uint8_t h[32], char out65[65]);
void ffds_hex16(const uint8_t h[16], char out33[33]);

/* Derive default sidecar path from main FLAC path (replace .flac or append .flatflacc). Caller frees. */
char *ffds_default_corr_path(const char *main_path);

/* Check if path ends with .flatflacc (case-insensitive) so directory recursion ignores sidecars. */
int ffds_is_corr_ext(const char *path);

/* Parse and validate header + payload CRC of a .flatflacc buffer. */
int ffds_parse_header(const uint8_t *buf, size_t len, FfdsHeader *hdr, char *err_buf, size_t err_cap);

/* Encode residual E = X - Y into a complete .flatflacc buffer (allocated via malloc; caller frees).
 * Also self-verifies by decoding E back and checking X' == X sample-for-sample. */
int ffds_encode(
    const AudioInput *orig_x,
    const AudioInput *base_y,
    uint8_t **out_buf,
    size_t *out_len,
    FfdsVerifyResult *vres
);

/* Decode .flatflacc against decoded base PCM Y and reconstruct X' = Y + E.
 * If out_pcm != NULL, writes reconstructed interleaved int32 PCM (frames * channels; caller frees).
 * Always verifies base_pcm_id, strict rail bounds (no saturation), and orig_pcm_id. */
int ffds_decode_and_verify(
    const AudioInput *base_y,
    const uint8_t *corr_buf,
    size_t corr_len,
    int32_t **out_pcm,
    FfdsVerifyResult *vres
);

/* Safe two-file commit: write temp files, flush/fsync, commit correction FIRST then main FLAC.
 * Rolls back newly-created correction file if main commit fails. Existing targets are never replaced. */
int ffds_write_pair_safe(
    const char *main_path,
    const uint8_t *main_buf,
    size_t main_len,
    const char *corr_path,
    const uint8_t *corr_buf,
    size_t corr_len,
    char *err_buf,
    size_t err_cap
);

/* Encode AudioInput PCM to standard RIFF/WAVE bytes (16/24-bit LE). Caller frees *out_buf. */
int ffds_encode_wav(const AudioInput *a, uint8_t **out_buf, size_t *out_len, char *err_buf, size_t err_cap);

/* Check if path ends with .wav (case-insensitive). */
int ffds_is_wav_ext(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* FLATFLAC_DUALSTREAM_H */
