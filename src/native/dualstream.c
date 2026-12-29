/* FlatFLAC 1.4.1 DualStream (.flatflacc) reversible correction sidecar codec.
 * Zero external dependencies: self-contained FIPS 180-4 SHA-256, IEEE CRC-32,
 * block-wise 3-way optimal (zero / fixed-width ZigZag / Golomb-Rice) encoder & decoder,
 * strict int64 reconstruction with rail overflow rejection, and safe two-file commit.
 */
#include "dualstream.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

/* =========================================================================
 * Little-Endian Helpers
 * ========================================================================= */
static inline void wr16le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}
static inline void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}
static inline void wr64le(uint8_t *p, uint64_t v) {
    wr32le(p, (uint32_t)(v & 0xFFFFFFFFu));
    wr32le(p + 4, (uint32_t)(v >> 32));
}
static inline uint16_t rd16le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static inline uint32_t rd32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint64_t rd64le(const uint8_t *p) {
    return (uint64_t)rd32le(p) | ((uint64_t)rd32le(p + 4) << 32);
}

/* =========================================================================
 * IEEE CRC-32
 * ========================================================================= */
static uint32_t g_crc32_tab[256];
static int g_crc32_init = 0;

static void crc32_init_tab(void) {
    if (g_crc32_init) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int b = 0; b < 8; b++) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crc32_tab[i] = c;
    }
    g_crc32_init = 1;
}

static uint32_t ffds_crc32(const uint8_t *data, size_t len) {
    crc32_init_tab();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c = g_crc32_tab[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

/* =========================================================================
 * FIPS 180-4 SHA-256 (streaming)
 * ========================================================================= */
typedef struct {
    uint32_t h[8];
    uint64_t total_len;
    uint8_t  buf[64];
    size_t   buf_len;
} Sha256Ctx;

static const uint32_t SHA256_K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t ror32(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }

static void sha256_compress(uint32_t h[8], const uint8_t blk[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[i * 4] << 24) | ((uint32_t)blk[i * 4 + 1] << 16) |
               ((uint32_t)blk[i * 4 + 2] << 8) | (uint32_t)blk[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + SHA256_K[i] + w[i];
        uint32_t S0 = ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static void sha256_init(Sha256Ctx *ctx) {
    ctx->h[0] = 0x6a09e667u; ctx->h[1] = 0xbb67ae85u;
    ctx->h[2] = 0x3c6ef372u; ctx->h[3] = 0xa54ff53au;
    ctx->h[4] = 0x510e527fu; ctx->h[5] = 0x9b05688cu;
    ctx->h[6] = 0x1f83d9abu; ctx->h[7] = 0x5be0cd19u;
    ctx->total_len = 0;
    ctx->buf_len = 0;
}

static void sha256_update(Sha256Ctx *ctx, const uint8_t *data, size_t len) {
    ctx->total_len += (uint64_t)len;
    size_t off = 0;
    if (ctx->buf_len > 0) {
        size_t take = 64 - ctx->buf_len;
        if (take > len) take = len;
        memcpy(ctx->buf + ctx->buf_len, data, take);
        ctx->buf_len += take;
        off += take;
        if (ctx->buf_len == 64) {
            sha256_compress(ctx->h, ctx->buf);
            ctx->buf_len = 0;
        }
    }
    while (off + 64 <= len) {
        sha256_compress(ctx->h, data + off);
        off += 64;
    }
    if (off < len) {
        ctx->buf_len = len - off;
        memcpy(ctx->buf, data + off, ctx->buf_len);
    }
}

static void sha256_final(Sha256Ctx *ctx, uint8_t out32[32]) {
    uint64_t bits = ctx->total_len * 8u;
    uint8_t pad = 0x80u;
    sha256_update(ctx, &pad, 1);
    uint8_t zeros[64] = {0};
    if (ctx->buf_len > 56) {
        sha256_update(ctx, zeros, 64 - ctx->buf_len);
    }
    if (ctx->buf_len < 56) {
        sha256_update(ctx, zeros, 56 - ctx->buf_len);
    }
    uint8_t be_len[8];
    for (int i = 0; i < 8; i++) be_len[i] = (uint8_t)((bits >> (56 - i * 8)) & 0xFFu);
    sha256_update(ctx, be_len, 8);
    for (int i = 0; i < 8; i++) {
        out32[i * 4]     = (uint8_t)((ctx->h[i] >> 24) & 0xFFu);
        out32[i * 4 + 1] = (uint8_t)((ctx->h[i] >> 16) & 0xFFu);
        out32[i * 4 + 2] = (uint8_t)((ctx->h[i] >> 8) & 0xFFu);
        out32[i * 4 + 3] = (uint8_t)(ctx->h[i] & 0xFFu);
    }
}

/* Matches preflight.py: struct.pack('<4sBIBBQ', b'FFPC', 1, sr, bits, ch, frames) + packed PCM */
void ffds_pcm_id(const int32_t *pcm, int32_t frames, int32_t sr, int32_t bits, int32_t ch, uint8_t out32[32]) {
    Sha256Ctx ctx;
    sha256_init(&ctx);
    uint8_t head[19];
    memcpy(head, "FFPC", 4);
    head[4] = 1;
    wr32le(head + 5, (uint32_t)sr);
    head[9] = (uint8_t)bits;
    head[10] = (uint8_t)ch;
    wr64le(head + 11, (uint64_t)(uint32_t)frames);
    sha256_update(&ctx, head, sizeof(head));

    const int bps = bits / 8;
    const size_t total_samples = (size_t)frames * (size_t)ch;
    uint8_t chunk[12288]; /* divisible by 2 and 3 */
    const size_t chunk_samps = sizeof(chunk) / (size_t)bps;
    for (size_t off = 0; off < total_samples; off += chunk_samps) {
        size_t cnt = total_samples - off;
        if (cnt > chunk_samps) cnt = chunk_samps;
        uint8_t *p = chunk;
        if (bps == 2) {
            for (size_t i = 0; i < cnt; i++) {
                uint32_t u = (uint32_t)pcm[off + i];
                *p++ = (uint8_t)(u & 0xFFu);
                *p++ = (uint8_t)((u >> 8) & 0xFFu);
            }
        } else {
            for (size_t i = 0; i < cnt; i++) {
                uint32_t u = (uint32_t)pcm[off + i];
                *p++ = (uint8_t)(u & 0xFFu);
                *p++ = (uint8_t)((u >> 8) & 0xFFu);
                *p++ = (uint8_t)((u >> 16) & 0xFFu);
            }
        }
        sha256_update(&ctx, chunk, cnt * (size_t)bps);
    }
    sha256_final(&ctx, out32);
}

void ffds_hex32(const uint8_t h[32], char out65[65]) {
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out65[i * 2]     = hx[(h[i] >> 4) & 0xFu];
        out65[i * 2 + 1] = hx[h[i] & 0xFu];
    }
    out65[64] = '\0';
}

void ffds_hex16(const uint8_t h[16], char out33[33]) {
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        out33[i * 2]     = hx[(h[i] >> 4) & 0xFu];
        out33[i * 2 + 1] = hx[h[i] & 0xFu];
    }
    out33[32] = '\0';
}

/* =========================================================================
 * Path & Extension Utilities
 * ========================================================================= */
static int ends_with_ci(const char *path, const char *ext) {
    if (!path || !ext) return 0;
    size_t lp = strlen(path), le = strlen(ext);
    if (lp < le) return 0;
    const char *p = path + lp - le;
    for (size_t i = 0; i < le; i++) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)ext[i])) return 0;
    }
    return 1;
}

int ffds_is_corr_ext(const char *path) { return ends_with_ci(path, FFDS_EXT); }
int ffds_is_wav_ext(const char *path)  { return ends_with_ci(path, ".wav"); }

char *ffds_default_corr_path(const char *main_path) {
    if (!main_path) return NULL;
    size_t lp = strlen(main_path);
    size_t le = strlen(FFDS_EXT);
    size_t stem = ends_with_ci(main_path, ".flac") ? (lp - 5) : lp;
    char *out = (char *)malloc(stem + le + 1);
    if (!out) return NULL;
    memcpy(out, main_path, stem);
    memcpy(out + stem, FFDS_EXT, le + 1);
    return out;
}

/* =========================================================================
 * LSB-First Bitstream Writer / Reader
 * ========================================================================= */
typedef struct {
    uint8_t *buf;
    size_t   len;
    size_t   cap;
    uint64_t bitbuf;
    unsigned bitcnt;
    int      oom;
} BitWriter;

static void bw_reserve(BitWriter *bw, size_t need) {
    if (bw->oom) return;
    if (bw->len + need <= bw->cap) return;
    size_t ncap = bw->cap ? bw->cap * 2 : 4096;
    while (ncap < bw->len + need) ncap *= 2;
    uint8_t *nb = (uint8_t *)realloc(bw->buf, ncap);
    if (!nb) { bw->oom = 1; return; }
    bw->buf = nb;
    bw->cap = ncap;
}

static inline void bw_put_byte(BitWriter *bw, uint8_t b) {
    bw_reserve(bw, 1);
    if (!bw->oom) bw->buf[bw->len++] = b;
}

static inline void bw_put_bits(BitWriter *bw, uint32_t val, unsigned nbits) {
    if (nbits == 0 || bw->oom) return;
    bw->bitbuf |= ((uint64_t)val << bw->bitcnt);
    bw->bitcnt += nbits;
    while (bw->bitcnt >= 8) {
        bw_put_byte(bw, (uint8_t)(bw->bitbuf & 0xFFu));
        bw->bitbuf >>= 8;
        bw->bitcnt -= 8;
    }
}

static inline void bw_put_unary_zero_then_one(BitWriter *bw, uint32_t q) {
    while (q >= 32) {
        bw_put_bits(bw, 0u, 32);
        q -= 32;
    }
    if (q > 0) bw_put_bits(bw, 0u, q);
    bw_put_bits(bw, 1u, 1);
}

static inline void bw_align_zero(BitWriter *bw) {
    if (bw->bitcnt > 0) {
        bw_put_byte(bw, (uint8_t)(bw->bitbuf & 0xFFu));
        bw->bitbuf = 0;
        bw->bitcnt = 0;
    }
}

typedef struct {
    const uint8_t *buf;
    size_t   len;
    size_t   pos;
    uint64_t bitbuf;
    unsigned bitcnt;
    int      err;
} BitReader;

static inline void br_fill(BitReader *br, unsigned need) {
    while (br->bitcnt < need && br->pos < br->len) {
        br->bitbuf |= ((uint64_t)br->buf[br->pos++]) << br->bitcnt;
        br->bitcnt += 8;
    }
}

static inline uint32_t br_get_bits(BitReader *br, unsigned nbits) {
    if (nbits == 0) return 0;
    br_fill(br, nbits);
    if (br->bitcnt < nbits) { br->err = 1; return 0; }
    uint32_t mask = (nbits == 32) ? 0xFFFFFFFFu : ((1u << nbits) - 1u);
    uint32_t v = (uint32_t)(br->bitbuf & mask);
    br->bitbuf >>= nbits;
    br->bitcnt -= nbits;
    return v;
}

static inline uint32_t br_get_unary(BitReader *br) {
    uint32_t q = 0;
    for (;;) {
        if (br->bitcnt == 0) {
            if (br->pos >= br->len) { br->err = 1; return 0; }
            br->bitbuf = br->buf[br->pos++];
            br->bitcnt = 8;
        }
        if (br->bitbuf & 1u) {
            br->bitbuf >>= 1;
            br->bitcnt -= 1;
            return q;
        }
        br->bitbuf >>= 1;
        br->bitcnt -= 1;
        q++;
        if (q > 4096u) { br->err = 1; return 0; }
    }
}

static inline int br_align_check_zero(BitReader *br) {
    /* Rewind any full unread bytes currently sitting in bitbuf so pos stays byte-exact! */
    unsigned rem_bits = br->bitcnt & 7u;
    if (rem_bits > 0) {
        uint64_t pad_mask = (UINT64_C(1) << rem_bits) - 1u;
        if ((br->bitbuf & pad_mask) != 0) { br->err = 1; return -1; }
        br->bitbuf >>= rem_bits;
        br->bitcnt -= rem_bits;
    }
    size_t rewind_bytes = br->bitcnt / 8u;
    br->pos -= rewind_bytes;
    br->bitbuf = 0;
    br->bitcnt = 0;
    return 0;
}

/* =========================================================================
 * Header Parsing & Validation
 * ========================================================================= */
int ffds_parse_header(const uint8_t *buf, size_t len, FfdsHeader *hdr, char *err_buf, size_t err_cap) {
    memset(hdr, 0, sizeof(*hdr));
    if (!buf || len < FFDS_HEADER_BYTES) {
        snprintf(err_buf, err_cap, "Correction file truncated (size=%zu < %u)", len, FFDS_HEADER_BYTES);
        return FFDS_ERR_TRUNCATED;
    }
    if (memcmp(buf, FFDS_MAGIC, 4) != 0) {
        snprintf(err_buf, err_cap, "Invalid correction file magic (expected FFDS)");
        return FFDS_ERR_MAGIC;
    }
    uint32_t stored_hcrc = rd32le(buf + 136);
    uint32_t calc_hcrc = ffds_crc32(buf, 136);
    if (stored_hcrc != calc_hcrc) {
        snprintf(err_buf, err_cap, "Correction header CRC-32 mismatch");
        return FFDS_ERR_HEADER_CRC;
    }
    hdr->version       = rd16le(buf + 4);
    hdr->header_bytes  = rd16le(buf + 6);
    hdr->flags         = rd32le(buf + 8);
    hdr->sample_rate   = rd32le(buf + 12);
    hdr->bits          = buf[16];
    hdr->channels      = buf[17];
    hdr->block_frames  = rd16le(buf + 18);
    hdr->total_frames  = rd64le(buf + 20);
    hdr->payload_bytes = rd64le(buf + 28);
    memcpy(hdr->base_pcm_id, buf + 36, 32);
    memcpy(hdr->orig_pcm_id, buf + 68, 32);
    memcpy(hdr->base_pcm_md5, buf + 100, 16);
    memcpy(hdr->orig_pcm_md5, buf + 116, 16);
    hdr->payload_crc32 = rd32le(buf + 132);
    hdr->header_crc32  = stored_hcrc;

    if (hdr->version != FFDS_VERSION || hdr->header_bytes != FFDS_HEADER_BYTES) {
        snprintf(err_buf, err_cap, "Unsupported correction format version=%u header_bytes=%u",
                 (unsigned)hdr->version, (unsigned)hdr->header_bytes);
        return FFDS_ERR_VERSION;
    }
    if ((hdr->flags & ~FFDS_FLAG_ZERO) != 0u) {
        snprintf(err_buf, err_cap, "Unknown correction flags 0x%08x", hdr->flags);
        return FFDS_ERR_FORMAT;
    }
    if ((hdr->bits != 16 && hdr->bits != 24) || (hdr->channels != 1 && hdr->channels != 2) ||
        hdr->sample_rate < 8000 || hdr->sample_rate > 384000 ||
        hdr->block_frames < 16 || hdr->block_frames > 4096 ||
        hdr->total_frames == 0 || hdr->total_frames > (uint64_t)(INT32_MAX / 2)) {
        snprintf(err_buf, err_cap, "Invalid correction stream parameters (sr=%u bits=%u ch=%u blk=%u frames=%llu)",
                 hdr->sample_rate, (unsigned)hdr->bits, (unsigned)hdr->channels,
                 (unsigned)hdr->block_frames, (unsigned long long)hdr->total_frames);
        return FFDS_ERR_FORMAT;
    }
    if (hdr->payload_bytes > (uint64_t)(SIZE_MAX - FFDS_HEADER_BYTES)) {
        snprintf(err_buf, err_cap, "Correction payload length overflow");
        return FFDS_ERR_FORMAT;
    }
    size_t expect_len = FFDS_HEADER_BYTES + (size_t)hdr->payload_bytes;
    if (len < expect_len) {
        snprintf(err_buf, err_cap, "Correction payload truncated (%zu < %zu bytes)", len, expect_len);
        return FFDS_ERR_TRUNCATED;
    }
    if (len > expect_len) {
        snprintf(err_buf, err_cap, "Unexpected trailing data in correction file (%zu > %zu bytes)", len, expect_len);
        return FFDS_ERR_TRAILING;
    }
    uint32_t calc_pcrc = ffds_crc32(buf + FFDS_HEADER_BYTES, (size_t)hdr->payload_bytes);
    if (calc_pcrc != hdr->payload_crc32) {
        snprintf(err_buf, err_cap, "Correction payload CRC-32 mismatch");
        return FFDS_ERR_PAYLOAD_CRC;
    }
    return FFDS_OK;
}

/* =========================================================================
 * Block-Wise Optimal Residual Codec Helpers
 * (Zero / Wasted-Bits + Truncated Binary / Golomb-Rice / Stereo qD2 M/S)
 * ========================================================================= */
static inline uint64_t zigzag64_enc(int64_t e) {
    return (e >= 0) ? ((uint64_t)e << 1) : (((uint64_t)(-e) << 1) - 1u);
}
static inline int64_t zigzag64_dec(uint64_t z) {
    return (z & 1u) ? -(int64_t)((z >> 1) + 1u) : (int64_t)(z >> 1);
}
static inline unsigned u64_bitwidth(uint64_t v) {
    unsigned w = 0;
    while (v) { v >>= 1; w++; }
    return w;
}
static inline unsigned ctz64_nz(uint64_t v) {
    unsigned c = 0;
    while ((v & 1u) == 0u) { v >>= 1; c++; }
    return c;
}
static inline int64_t ffds_asr64(int64_t v, unsigned s) {
    if (s == 0) return v;
    if (v >= 0) return v >> s;
    return -(((-v) + ((INT64_C(1) << s) - 1)) >> s);
}

static inline size_t uvarint_size(uint64_t v) {
    size_t n = 1;
    while (v >= 0x80u) { v >>= 7; n++; }
    return n;
}
static inline void bw_put_uvarint(BitWriter *bw, uint64_t v) {
    while (v >= 0x80u) {
        bw_put_byte(bw, (uint8_t)((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
    bw_put_byte(bw, (uint8_t)v);
}
static inline int br_get_uvarint(BitReader *br, uint64_t *out) {
    uint64_t v = 0;
    unsigned shift = 0;
    for (int i = 0; i < 6; i++) {
        if (br->pos >= br->len) { br->err = 1; return -1; }
        uint8_t b = br->buf[br->pos++];
        if (i == 5 && (b & 0xFEu)) { br->err = 1; return -1; }
        v |= (uint64_t)(b & 0x7Fu) << shift;
        if ((b & 0x80u) == 0u) {
            if (i > 0 && b == 0u) { br->err = 1; return -1; } /* reject non-canonical overlong varint */
            *out = v;
            return 0;
        }
        shift += 7;
    }
    br->err = 1;
    return -1;
}

static void encode_subblock(BitWriter *bw, const int64_t *vals, unsigned bn, int bits) {
    uint64_t or_all = 0;
    for (unsigned i = 0; i < bn; i++) {
        int64_t v = vals[i];
        or_all |= (uint64_t)(v < 0 ? -v : v);
    }
    if (or_all == 0) {
        bw_put_byte(bw, 0x00u);
        return;
    }
    unsigned tz = ctz64_nz(or_all);
    if (tz > (unsigned)(bits - 1)) tz = (unsigned)(bits - 1);

    int64_t sv[FFDS_BLOCK_FRAMES];
    uint64_t zblk[FFDS_BLOCK_FRAMES];
    int64_t min_v = INT64_MAX, max_v = INT64_MIN;
    uint64_t max_z = 0, sum_z = 0;
    for (unsigned i = 0; i < bn; i++) {
        int64_t s = ffds_asr64(vals[i], tz);
        sv[i] = s;
        if (s < min_v) min_v = s;
        if (s > max_v) max_v = s;
        uint64_t z = zigzag64_enc(s);
        zblk[i] = z;
        if (z > max_z) max_z = z;
        sum_z += z;
    }

    /* Candidate 1: Mode 1 — Range-tight Truncated Binary after >> tz */
    uint64_t r_m1 = (uint64_t)(max_v - min_v);
    uint64_t R = r_m1 + 1u;
    size_t tb_hdr = 1u + uvarint_size(zigzag64_enc(min_v)) + uvarint_size(r_m1);
    size_t tb_bytes = tb_hdr;
    unsigned tb_k = 0;
    uint64_t tb_u = 0;
    if (R > 1u) {
        tb_k = u64_bitwidth(r_m1);
        tb_u = (UINT64_C(1) << tb_k) - R;
        uint64_t tb_bits = 0;
        if (tb_u == 0u) {
            tb_bits = (uint64_t)bn * tb_k;
        } else {
            for (unsigned i = 0; i < bn; i++) {
                uint64_t d = (uint64_t)(sv[i] - min_v);
                tb_bits += (d < tb_u) ? (tb_k - 1u) : tb_k;
            }
        }
        tb_bytes = tb_hdr + (size_t)((tb_bits + 7u) / 8u);
    }

    /* Candidate 2: Mode 2 (tz==0) or Mode 3 (tz>0) — Golomb-Rice on ZigZag(sv) */
    size_t rice_hdr = (tz == 0u) ? 1u : 2u;
    int best_k = -1;
    size_t best_rice_bytes = tb_bytes; /* strictly smaller required to prefer Rice */
    unsigned k_est = u64_bitwidth(sum_z / bn);
    unsigned k_lo = (k_est >= 2u) ? (k_est - 2u) : 0u;
    unsigned k_hi = (k_est + 2u <= (unsigned)(bits + 1)) ? (k_est + 2u) : (unsigned)(bits + 1);
    for (unsigned k = k_lo; k <= k_hi; k++) {
        if ((max_z >> k) > 128u) continue;
        uint64_t total_bits = 0;
        for (unsigned i = 0; i < bn; i++) {
            total_bits += (zblk[i] >> k) + 1u + (uint64_t)k;
        }
        size_t rbytes = rice_hdr + (size_t)((total_bits + 7u) / 8u);
        if (rbytes < best_rice_bytes) {
            best_rice_bytes = rbytes;
            best_k = (int)k;
        }
    }

    if (best_k >= 0) {
        unsigned k = (unsigned)best_k;
        uint64_t rmask = (k == 0u) ? 0u : ((UINT64_C(1) << k) - 1u);
        if (tz == 0u) {
            bw_put_byte(bw, (uint8_t)(0x80u | k));
        } else {
            bw_put_byte(bw, (uint8_t)(0xC0u | k));
            bw_put_byte(bw, (uint8_t)tz);
        }
        for (unsigned i = 0; i < bn; i++) {
            bw_put_unary_zero_then_one(bw, (uint32_t)(zblk[i] >> k));
            if (k > 0u) bw_put_bits(bw, (uint32_t)(zblk[i] & rmask), k);
        }
        bw_align_zero(bw);
    } else {
        bw_put_byte(bw, (uint8_t)(0x40u | tz));
        bw_put_uvarint(bw, zigzag64_enc(min_v));
        bw_put_uvarint(bw, r_m1);
        if (R > 1u) {
            if (tb_u == 0u) {
                for (unsigned i = 0; i < bn; i++) {
                    bw_put_bits(bw, (uint32_t)(sv[i] - min_v), tb_k);
                }
            } else {
                for (unsigned i = 0; i < bn; i++) {
                    uint64_t d = (uint64_t)(sv[i] - min_v);
                    if (d < tb_u) {
                        bw_put_bits(bw, (uint32_t)d, tb_k - 1u);
                    } else {
                        uint64_t t = d - tb_u;
                        bw_put_bits(bw, (uint32_t)(tb_u + (t >> 1)), tb_k - 1u);
                        bw_put_bits(bw, (uint32_t)(t & 1u), 1u);
                    }
                }
            }
            bw_align_zero(bw);
        }
    }
}

static int decode_subblock(BitReader *br, int64_t *out_vals, unsigned bn, int bits, char *err_buf, size_t err_cap) {
    if (br->pos >= br->len) {
        snprintf(err_buf, err_cap, "Unexpected end of correction payload");
        return FFDS_ERR_TRUNCATED;
    }
    uint8_t bh = br->buf[br->pos++];
    unsigned mode = bh >> 6;
    unsigned param = bh & 0x3Fu;
    const unsigned max_tz = (unsigned)(bits - 1);
    const unsigned max_k = (unsigned)(bits + 1);
    const int64_t max_mag = INT64_C(1) << (bits + 2);

    if (mode == 0u) {
        if (param != 0u) {
            snprintf(err_buf, err_cap, "Invalid zero-block header 0x%02x", bh);
            return FFDS_ERR_DECODE;
        }
        memset(out_vals, 0, (size_t)bn * sizeof(int64_t));
        return FFDS_OK;
    } else if (mode == 1u) {
        unsigned tz = param;
        if (tz > max_tz) {
            snprintf(err_buf, err_cap, "Invalid wasted_bits shift tz=%u (max %u)", tz, max_tz);
            return FFDS_ERR_DECODE;
        }
        uint64_t min_zz = 0, r_m1 = 0;
        if (br_get_uvarint(br, &min_zz) != 0 || br_get_uvarint(br, &r_m1) != 0) {
            snprintf(err_buf, err_cap, "Truncated/invalid Truncated-Binary sub-block header");
            return FFDS_ERR_DECODE;
        }
        int64_t min_v = zigzag64_dec(min_zz);
        if (r_m1 > (UINT64_C(1) << (bits + 2)) || min_v < -max_mag || min_v > max_mag) {
            snprintf(err_buf, err_cap, "Out-of-range Truncated-Binary sub-block bounds");
            return FFDS_ERR_RANGE;
        }
        uint64_t R = r_m1 + 1u;
        if (R == 1u) {
            int64_t v = min_v << tz;
            for (unsigned i = 0; i < bn; i++) out_vals[i] = v;
            return FFDS_OK;
        }
        unsigned k = u64_bitwidth(r_m1);
        if (k == 0u || k > (unsigned)(bits + 3)) {
            snprintf(err_buf, err_cap, "Invalid Truncated-Binary width k=%u", k);
            return FFDS_ERR_DECODE;
        }
        uint64_t u = (UINT64_C(1) << k) - R;
        if (u == 0u) {
            for (unsigned i = 0; i < bn; i++) {
                uint32_t d = br_get_bits(br, k);
                if (br->err) { snprintf(err_buf, err_cap, "Truncated Truncated-Binary block"); return FFDS_ERR_TRUNCATED; }
                out_vals[i] = (min_v + (int64_t)d) << tz;
            }
        } else {
            for (unsigned i = 0; i < bn; i++) {
                uint32_t x = br_get_bits(br, k - 1u);
                if (br->err) { snprintf(err_buf, err_cap, "Truncated Truncated-Binary block"); return FFDS_ERR_TRUNCATED; }
                uint64_t d;
                if ((uint64_t)x < u) {
                    d = (uint64_t)x;
                } else {
                    uint32_t b = br_get_bits(br, 1u);
                    if (br->err) { snprintf(err_buf, err_cap, "Truncated Truncated-Binary block"); return FFDS_ERR_TRUNCATED; }
                    d = u + (((uint64_t)x - u) << 1) + (uint64_t)b;
                    if (d >= R) { snprintf(err_buf, err_cap, "Truncated-Binary symbol overflow"); return FFDS_ERR_DECODE; }
                }
                out_vals[i] = (min_v + (int64_t)d) << tz;
            }
        }
        if (br_align_check_zero(br) != 0) {
            snprintf(err_buf, err_cap, "Non-zero padding bits in Truncated-Binary block");
            return FFDS_ERR_DECODE;
        }
        return FFDS_OK;
    } else {
        /* Mode 2 (tz=0) or Mode 3 (1-byte tz in 1..max_tz): Golomb-Rice */
        unsigned k = param;
        if (k > max_k) {
            snprintf(err_buf, err_cap, "Invalid Rice parameter k=%u (max %u)", k, max_k);
            return FFDS_ERR_DECODE;
        }
        unsigned tz = 0u;
        if (mode == 3u) {
            if (br->pos >= br->len) {
                snprintf(err_buf, err_cap, "Truncated shifted-Rice sub-block header");
                return FFDS_ERR_TRUNCATED;
            }
            tz = br->buf[br->pos++];
            if (tz == 0u || tz > max_tz) {
                snprintf(err_buf, err_cap, "Invalid shifted-Rice tz=%u", tz);
                return FFDS_ERR_DECODE;
            }
        }
        for (unsigned i = 0; i < bn; i++) {
            uint32_t q = br_get_unary(br);
            uint32_t r = br_get_bits(br, k);
            if (br->err || (uint64_t)q > (UINT64_C(1) << (30u - (k > 29u ? 29u : k)))) {
                snprintf(err_buf, err_cap, "Corrupted/truncated Rice residual block");
                return FFDS_ERR_DECODE;
            }
            uint64_t z = ((uint64_t)q << k) | (uint64_t)r;
            int64_t s = zigzag64_dec(z);
            if (s < -max_mag || s > max_mag) {
                snprintf(err_buf, err_cap, "Rice residual magnitude out of range");
                return FFDS_ERR_RANGE;
            }
            out_vals[i] = s << tz;
        }
        if (br_align_check_zero(br) != 0) {
            snprintf(err_buf, err_cap, "Non-zero padding bits in Rice block");
            return FFDS_ERR_DECODE;
        }
        return FFDS_OK;
    }
}

/* =========================================================================
 * Block-Wise Optimal Residual Encoder
 * ========================================================================= */
int ffds_encode(
    const AudioInput *orig_x,
    const AudioInput *base_y,
    uint8_t **out_buf,
    size_t *out_len,
    FfdsVerifyResult *vres
) {
    if (vres) memset(vres, 0, sizeof(*vres));
    *out_buf = NULL; *out_len = 0;
    if (!orig_x || !base_y || !orig_x->pcm || !base_y->pcm ||
        orig_x->frames <= 0 || orig_x->frames != base_y->frames ||
        orig_x->channels != base_y->channels || orig_x->bits != base_y->bits ||
        orig_x->sample_rate != base_y->sample_rate ||
        (orig_x->bits != 16 && orig_x->bits != 24) ||
        (orig_x->channels != 1 && orig_x->channels != 2)) {
        if (vres) {
            vres->error_code = FFDS_ERR_FORMAT;
            snprintf(vres->error_msg, sizeof(vres->error_msg), "PCM geometry mismatch between input X and decoded base Y");
        }
        return FFDS_ERR_FORMAT;
    }

    const int32_t n = orig_x->frames;
    const int32_t ch = orig_x->channels;
    const int32_t bits = orig_x->bits;
    const int32_t sr = orig_x->sample_rate;
    const unsigned blk = FFDS_BLOCK_FRAMES;

    uint8_t base_id[32], orig_id[32];
    uint8_t base_md5[16], orig_md5[16];
    ffds_pcm_id(base_y->pcm, n, sr, bits, ch, base_id);
    ffds_pcm_id(orig_x->pcm, n, sr, bits, ch, orig_id);
    ff_md5_pcm(base_y->pcm, n, ch, bits, base_md5);
    ff_md5_pcm(orig_x->pcm, n, ch, bits, orig_md5);

    BitWriter bw;
    memset(&bw, 0, sizeof(bw));
    bw_reserve(&bw, FFDS_HEADER_BYTES + (size_t)n * (size_t)ch);
    if (bw.oom) {
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "Out of memory"); }
        return FFDS_ERR_OOM;
    }
    bw.len = FFDS_HEADER_BYTES;

    int all_zero = 1;
    int32_t max_abs_err = 0;

    int64_t eL[FFDS_BLOCK_FRAMES], eR[FFDS_BLOCK_FRAMES];
    int64_t em[FFDS_BLOCK_FRAMES], esh[FFDS_BLOCK_FRAMES];
    BitWriter bw_lr, bw_ms;
    memset(&bw_lr, 0, sizeof(bw_lr));
    memset(&bw_ms, 0, sizeof(bw_ms));
    bw_reserve(&bw_lr, FFDS_BLOCK_FRAMES * 10 + 64);
    bw_reserve(&bw_ms, FFDS_BLOCK_FRAMES * 10 + 64);
    if (bw_lr.oom || bw_ms.oom) {
        free(bw.buf); free(bw_lr.buf); free(bw_ms.buf);
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "Out of memory"); }
        return FFDS_ERR_OOM;
    }

    for (int32_t pos = 0; pos < n && !bw.oom; pos += (int32_t)blk) {
        unsigned bn = (unsigned)((n - pos > (int32_t)blk) ? (int32_t)blk : (n - pos));
        if (ch == 1) {
            uint64_t or0 = 0;
            for (unsigned i = 0; i < bn; i++) {
                size_t idx = (size_t)(pos + (int32_t)i);
                int64_t e = (int64_t)orig_x->pcm[idx] - (int64_t)base_y->pcm[idx];
                int64_t ae = (e < 0) ? -e : e;
                if (ae > max_abs_err) max_abs_err = (int32_t)ae;
                eL[i] = e;
                or0 |= (uint64_t)ae;
            }
            if (or0 != 0) all_zero = 0;
            encode_subblock(&bw, eL, bn, bits);
        } else {
            uint64_t or_all = 0;
            for (unsigned i = 0; i < bn; i++) {
                size_t idx = (size_t)(pos + (int32_t)i) * 2u;
                int64_t l = (int64_t)orig_x->pcm[idx] - (int64_t)base_y->pcm[idx];
                int64_t r = (int64_t)orig_x->pcm[idx + 1u] - (int64_t)base_y->pcm[idx + 1u];
                int64_t al = (l < 0) ? -l : l;
                int64_t ar = (r < 0) ? -r : r;
                if (al > max_abs_err) max_abs_err = (int32_t)al;
                if (ar > max_abs_err) max_abs_err = (int32_t)ar;
                eL[i] = l;
                eR[i] = r;
                or_all |= (uint64_t)al | (uint64_t)ar;
            }
            if (or_all == 0) {
                bw_put_byte(&bw, 0x00u);
                continue;
            }
            all_zero = 0;

            /* Option A: Independent L + R */
            bw_lr.len = 0; bw_lr.bitbuf = 0; bw_lr.bitcnt = 0;
            bw_put_byte(&bw_lr, 0x01u);
            encode_subblock(&bw_lr, eL, bn, bits);
            encode_subblock(&bw_lr, eR, bn, bits);

            /* Option B: Rotated qD_2 M/S parity bijection after common >> tz */
            unsigned tz = ctz64_nz(or_all);
            if (tz > (unsigned)(bits - 1)) tz = (unsigned)(bits - 1);
            for (unsigned i = 0; i < bn; i++) {
                int64_t ls = ffds_asr64(eL[i], tz);
                int64_t rs = ffds_asr64(eR[i], tz);
                int64_t m = ls + rs;
                int64_t odd = (int64_t)(((uint64_t)m) & 1u);
                em[i] = m;
                esh[i] = ffds_asr64(ls - rs - odd, 1u);
            }
            bw_ms.len = 0; bw_ms.bitbuf = 0; bw_ms.bitcnt = 0;
            bw_put_byte(&bw_ms, (uint8_t)((tz << 2) | 0x02u));
            encode_subblock(&bw_ms, em, bn, bits);
            encode_subblock(&bw_ms, esh, bn, bits);

            if (bw_lr.oom || bw_ms.oom) { bw.oom = 1; break; }
            const BitWriter *win = (bw_ms.len < bw_lr.len) ? &bw_ms : &bw_lr;
            bw_reserve(&bw, win->len);
            if (!bw.oom) {
                memcpy(bw.buf + bw.len, win->buf, win->len);
                bw.len += win->len;
            }
        }
    }

    free(bw_lr.buf);
    free(bw_ms.buf);

    if (bw.oom) {
        free(bw.buf);
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "Out of memory encoding correction"); }
        return FFDS_ERR_OOM;
    }

    uint64_t payload_bytes = (uint64_t)(bw.len - FFDS_HEADER_BYTES);
    uint32_t pcrc = ffds_crc32(bw.buf + FFDS_HEADER_BYTES, (size_t)payload_bytes);

    uint8_t *h = bw.buf;
    memcpy(h, FFDS_MAGIC, 4);
    wr16le(h + 4, (uint16_t)FFDS_VERSION);
    wr16le(h + 6, (uint16_t)FFDS_HEADER_BYTES);
    wr32le(h + 8, all_zero ? FFDS_FLAG_ZERO : 0u);
    wr32le(h + 12, (uint32_t)sr);
    h[16] = (uint8_t)bits;
    h[17] = (uint8_t)ch;
    wr16le(h + 18, (uint16_t)blk);
    wr64le(h + 20, (uint64_t)(uint32_t)n);
    wr64le(h + 28, payload_bytes);
    memcpy(h + 36, base_id, 32);
    memcpy(h + 68, orig_id, 32);
    memcpy(h + 100, base_md5, 16);
    memcpy(h + 116, orig_md5, 16);
    wr32le(h + 132, pcrc);
    wr32le(h + 136, ffds_crc32(h, 136));

    /* Mandatory generation self-verify: independently decode and compare sample-for-sample with X */
    int32_t *recon = NULL;
    FfdsVerifyResult chk = {0};
    int rc_v = ffds_decode_and_verify(base_y, bw.buf, bw.len, &recon, &chk);
    if (rc_v != FFDS_OK || !recon ||
        memcmp(recon, orig_x->pcm, (size_t)n * (size_t)ch * sizeof(int32_t)) != 0) {
        free(recon);
        free(bw.buf);
        if (vres) {
            *vres = chk;
            vres->ok = 0;
            if (!vres->error_code) vres->error_code = FFDS_ERR_ORIG_MISMATCH;
            if (!vres->error_msg[0]) snprintf(vres->error_msg, sizeof(vres->error_msg), "Self-verification PCM mismatch");
        }
        return rc_v != FFDS_OK ? rc_v : FFDS_ERR_ORIG_MISMATCH;
    }
    free(recon);

    if (vres) {
        *vres = chk;
        vres->max_abs_err = max_abs_err;
    }
    *out_buf = bw.buf;
    *out_len = bw.len;
    return FFDS_OK;
}

/* =========================================================================
 * Decoder & Pair Verifier (Strict Bounds, Zero Saturation)
 * ========================================================================= */
int ffds_decode_and_verify(
    const AudioInput *base_y,
    const uint8_t *corr_buf,
    size_t corr_len,
    int32_t **out_pcm,
    FfdsVerifyResult *vres
) {
    if (vres) memset(vres, 0, sizeof(*vres));
    if (out_pcm) *out_pcm = NULL;

    FfdsHeader hdr;
    char err[256] = {0};
    int rc_h = ffds_parse_header(corr_buf, corr_len, &hdr, err, sizeof(err));
    if (rc_h != FFDS_OK) {
        if (vres) {
            vres->error_code = rc_h;
            snprintf(vres->error_msg, sizeof(vres->error_msg), "%s", err);
        }
        return rc_h;
    }
    if (vres) {
        vres->total_frames = hdr.total_frames;
        vres->corr_bytes = corr_len;
        vres->is_zero_residual = (hdr.flags & FFDS_FLAG_ZERO) != 0;
        memcpy(vres->base_pcm_md5, hdr.base_pcm_md5, 16);
        memcpy(vres->orig_pcm_md5, hdr.orig_pcm_md5, 16);
        ffds_hex32(hdr.base_pcm_id, vres->base_pcm_id_hex);
        ffds_hex32(hdr.orig_pcm_id, vres->orig_pcm_id_hex);
        ffds_hex16(hdr.base_pcm_md5, vres->base_pcm_md5_hex);
        ffds_hex16(hdr.orig_pcm_md5, vres->orig_pcm_md5_hex);
    }

    if (!base_y || !base_y->pcm ||
        (uint32_t)base_y->sample_rate != hdr.sample_rate ||
        (uint8_t)base_y->bits != hdr.bits ||
        (uint8_t)base_y->channels != hdr.channels ||
        (uint64_t)(uint32_t)base_y->frames != hdr.total_frames) {
        if (vres) {
            vres->error_code = FFDS_ERR_BASE_MISMATCH;
            snprintf(vres->error_msg, sizeof(vres->error_msg),
                     "Main FLAC format/frame count mismatch (main=%dx%dch %db/%dHz vs corr=%llux%uch %ub/%uHz)",
                     base_y ? base_y->frames : 0, base_y ? base_y->channels : 0,
                     base_y ? base_y->bits : 0, base_y ? base_y->sample_rate : 0,
                     (unsigned long long)hdr.total_frames, (unsigned)hdr.channels,
                     (unsigned)hdr.bits, hdr.sample_rate);
        }
        return FFDS_ERR_BASE_MISMATCH;
    }

    uint8_t actual_base_id[32], actual_base_md5[16];
    ffds_pcm_id(base_y->pcm, base_y->frames, base_y->sample_rate, base_y->bits, base_y->channels, actual_base_id);
    ff_md5_pcm(base_y->pcm, base_y->frames, base_y->channels, base_y->bits, actual_base_md5);
    int base_sha_ok = (memcmp(actual_base_id, hdr.base_pcm_id, 32) == 0);
    int base_md5_ok = (memcmp(actual_base_md5, hdr.base_pcm_md5, 16) == 0);
    if (vres) {
        vres->base_match = base_sha_ok;
        vres->base_md5_match = base_md5_ok;
    }
    if (!base_sha_ok || !base_md5_ok) {
        if (vres) {
            vres->error_code = FFDS_ERR_BASE_MISMATCH;
            snprintf(vres->error_msg, sizeof(vres->error_msg),
                     "Main FLAC decoded PCM hash mismatch (sha256=%s md5=%s); refusing merge/restore",
                     base_sha_ok ? "ok" : "MISMATCH", base_md5_ok ? "ok" : "MISMATCH");
        }
        return FFDS_ERR_BASE_MISMATCH;
    }

    const int32_t n = base_y->frames;
    const int32_t ch = base_y->channels;
    const int32_t bits = base_y->bits;
    const int64_t lim_lo = -(INT64_C(1) << (bits - 1));
    const int64_t lim_hi = (INT64_C(1) << (bits - 1)) - 1;
    const unsigned blk = hdr.block_frames;

    if ((size_t)n > SIZE_MAX / ((size_t)ch * sizeof(int32_t))) {
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "PCM allocation overflow"); }
        return FFDS_ERR_OOM;
    }
    int32_t *recon = (int32_t *)malloc((size_t)n * (size_t)ch * sizeof(int32_t));
    if (!recon) {
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "Out of memory"); }
        return FFDS_ERR_OOM;
    }

    BitReader br;
    memset(&br, 0, sizeof(br));
    br.buf = corr_buf + FFDS_HEADER_BYTES;
    br.len = (size_t)hdr.payload_bytes;

    int64_t *b0 = (int64_t *)malloc((size_t)blk * sizeof(int64_t));
    int64_t *b1 = (int64_t *)malloc((size_t)blk * sizeof(int64_t));
    if (!b0 || !b1) {
        free(b0); free(b1); free(recon);
        if (vres) { vres->error_code = FFDS_ERR_OOM; snprintf(vres->error_msg, sizeof(vres->error_msg), "Out of memory"); }
        return FFDS_ERR_OOM;
    }

    int32_t max_abs_err = 0;
    for (int32_t pos = 0; pos < n; pos += (int32_t)blk) {
        unsigned bn = (unsigned)((n - pos > (int32_t)blk) ? (int32_t)blk : (n - pos));
        if (ch == 1) {
            int rc = decode_subblock(&br, b0, bn, bits, err, sizeof(err));
            if (rc != FFDS_OK) {
                free(b0); free(b1); free(recon);
                if (vres) { vres->error_code = rc; snprintf(vres->error_msg, sizeof(vres->error_msg), "%s", err); }
                return rc;
            }
            for (unsigned i = 0; i < bn; i++) {
                size_t idx = (size_t)(pos + (int32_t)i);
                int64_t e = b0[i];
                int64_t ae = (e < 0) ? -e : e;
                if (ae > max_abs_err) max_abs_err = (int32_t)ae;
                int64_t xv = (int64_t)base_y->pcm[idx] + e;
                if (xv < lim_lo || xv > lim_hi) {
                    free(b0); free(b1); free(recon);
                    if (vres) { vres->error_code = FFDS_ERR_RANGE; snprintf(vres->error_msg, sizeof(vres->error_msg), "Restored sample out of %d-bit signed range (%lld)", bits, (long long)xv); }
                    return FFDS_ERR_RANGE;
                }
                recon[idx] = (int32_t)xv;
            }
        } else {
            if (br.pos >= br.len) {
                free(b0); free(b1); free(recon);
                if (vres) { vres->error_code = FFDS_ERR_TRUNCATED; snprintf(vres->error_msg, sizeof(vres->error_msg), "Unexpected end of stereo correction payload"); }
                return FFDS_ERR_TRUNCATED;
            }
            uint8_t sbh = br.buf[br.pos++];
            unsigned smode = sbh & 0x03u;
            if (sbh == 0x00u) {
                for (unsigned i = 0; i < bn; i++) {
                    size_t idx = (size_t)(pos + (int32_t)i) * 2u;
                    recon[idx] = base_y->pcm[idx];
                    recon[idx + 1u] = base_y->pcm[idx + 1u];
                }
            } else if (sbh == 0x01u) {
                int rc0 = decode_subblock(&br, b0, bn, bits, err, sizeof(err));
                int rc1 = (rc0 == FFDS_OK) ? decode_subblock(&br, b1, bn, bits, err, sizeof(err)) : rc0;
                if (rc1 != FFDS_OK) {
                    free(b0); free(b1); free(recon);
                    if (vres) { vres->error_code = rc1; snprintf(vres->error_msg, sizeof(vres->error_msg), "%s", err); }
                    return rc1;
                }
                for (unsigned i = 0; i < bn; i++) {
                    size_t idx = (size_t)(pos + (int32_t)i) * 2u;
                    int64_t el = b0[i], er = b1[i];
                    int64_t al = (el < 0) ? -el : el, ar = (er < 0) ? -er : er;
                    if (al > max_abs_err) max_abs_err = (int32_t)al;
                    if (ar > max_abs_err) max_abs_err = (int32_t)ar;
                    int64_t xl = (int64_t)base_y->pcm[idx] + el;
                    int64_t xr = (int64_t)base_y->pcm[idx + 1u] + er;
                    if (xl < lim_lo || xl > lim_hi || xr < lim_lo || xr > lim_hi) {
                        free(b0); free(b1); free(recon);
                        if (vres) { vres->error_code = FFDS_ERR_RANGE; snprintf(vres->error_msg, sizeof(vres->error_msg), "Restored stereo sample out of %d-bit signed range", bits); }
                        return FFDS_ERR_RANGE;
                    }
                    recon[idx] = (int32_t)xl;
                    recon[idx + 1u] = (int32_t)xr;
                }
            } else if (smode == 2u) {
                unsigned tz = sbh >> 2;
                if (tz >= (unsigned)bits) {
                    free(b0); free(b1); free(recon);
                    if (vres) { vres->error_code = FFDS_ERR_DECODE; snprintf(vres->error_msg, sizeof(vres->error_msg), "Invalid stereo M/S shift tz=%u", tz); }
                    return FFDS_ERR_DECODE;
                }
                int rc0 = decode_subblock(&br, b0, bn, bits, err, sizeof(err));
                int rc1 = (rc0 == FFDS_OK) ? decode_subblock(&br, b1, bn, bits, err, sizeof(err)) : rc0;
                if (rc1 != FFDS_OK) {
                    free(b0); free(b1); free(recon);
                    if (vres) { vres->error_code = rc1; snprintf(vres->error_msg, sizeof(vres->error_msg), "%s", err); }
                    return rc1;
                }
                for (unsigned i = 0; i < bn; i++) {
                    size_t idx = (size_t)(pos + (int32_t)i) * 2u;
                    int64_t m = b0[i];
                    int64_t odd = (int64_t)(((uint64_t)m) & 1u);
                    int64_t s = (b1[i] * 2) + odd;
                    int64_t el = ffds_asr64(m + s, 1u) << tz;
                    int64_t er = ffds_asr64(m - s, 1u) << tz;
                    int64_t al = (el < 0) ? -el : el, ar = (er < 0) ? -er : er;
                    if (al > max_abs_err) max_abs_err = (int32_t)al;
                    if (ar > max_abs_err) max_abs_err = (int32_t)ar;
                    int64_t xl = (int64_t)base_y->pcm[idx] + el;
                    int64_t xr = (int64_t)base_y->pcm[idx + 1u] + er;
                    if (xl < lim_lo || xl > lim_hi || xr < lim_lo || xr > lim_hi) {
                        free(b0); free(b1); free(recon);
                        if (vres) { vres->error_code = FFDS_ERR_RANGE; snprintf(vres->error_msg, sizeof(vres->error_msg), "Restored stereo M/S sample out of %d-bit signed range", bits); }
                        return FFDS_ERR_RANGE;
                    }
                    recon[idx] = (int32_t)xl;
                    recon[idx + 1u] = (int32_t)xr;
                }
            } else {
                free(b0); free(b1); free(recon);
                if (vres) { vres->error_code = FFDS_ERR_DECODE; snprintf(vres->error_msg, sizeof(vres->error_msg), "Invalid stereo block header 0x%02x", sbh); }
                return FFDS_ERR_DECODE;
            }
        }
    }
    free(b0);
    free(b1);

    if (br.pos != br.len) {
        free(recon);
        if (vres) {
            vres->error_code = FFDS_ERR_TRAILING;
            snprintf(vres->error_msg, sizeof(vres->error_msg), "Trailing bytes inside correction payload (%zu != %zu)", br.pos, br.len);
        }
        return FFDS_ERR_TRAILING;
    }

    uint8_t actual_orig_id[32], actual_orig_md5[16];
    ffds_pcm_id(recon, n, base_y->sample_rate, bits, ch, actual_orig_id);
    ff_md5_pcm(recon, n, ch, bits, actual_orig_md5);
    int orig_sha_ok = (memcmp(actual_orig_id, hdr.orig_pcm_id, 32) == 0);
    int orig_md5_ok = (memcmp(actual_orig_md5, hdr.orig_pcm_md5, 16) == 0);
    if (vres) {
        vres->orig_match = orig_sha_ok;
        vres->orig_md5_match = orig_md5_ok;
    }
    if (!orig_sha_ok || !orig_md5_ok) {
        free(recon);
        if (vres) {
            vres->error_code = FFDS_ERR_ORIG_MISMATCH;
            snprintf(vres->error_msg, sizeof(vres->error_msg),
                     "Reconstructed PCM hash mismatch (sha256=%s md5=%s); refusing merge/restore",
                     orig_sha_ok ? "ok" : "MISMATCH", orig_md5_ok ? "ok" : "MISMATCH");
        }
        return FFDS_ERR_ORIG_MISMATCH;
    }

    if (vres) {
        vres->ok = 1;
        vres->error_code = FFDS_OK;
        vres->max_abs_err = max_abs_err;
    }
    if (out_pcm) *out_pcm = recon;
    else free(recon);
    return FFDS_OK;
}

/* =========================================================================
 * Safe Two-File Commit (Correction First, Main FLAC Second, Scoped Rollback)
 * ========================================================================= */
int ffds_write_pair_safe(
    const char *main_path,
    const uint8_t *main_buf,
    size_t main_len,
    const char *corr_path,
    const uint8_t *corr_buf,
    size_t corr_len,
    char *err_buf,
    size_t err_cap
) {
    if (!main_path || !corr_path || strcmp(main_path, "-") == 0 || strcmp(corr_path, "-") == 0) {
        snprintf(err_buf, err_cap, "DualStream does not support stdout/pipe output");
        return 2;
    }
    if (ff_same_file(main_path, corr_path)) {
        snprintf(err_buf, err_cap, "Main and correction paths resolve to the same file");
        return 2;
    }
    int corr_existed_before = ff_file_exists(corr_path);
    int main_existed_before = ff_file_exists(main_path);
    if (corr_existed_before || main_existed_before) {
        snprintf(err_buf, err_cap, "Output pair target already exists (choose a new name or --skip-existing)");
        return 2;
    }
    /* Commit correction file FIRST, then main FLAC SECOND.
       If main commit fails, roll back correction ONLY if this task created it. */
    int rc_c = ff_write_file_atomic(corr_path, corr_buf, corr_len, 0, err_buf, err_cap);
    if (rc_c != 0) return rc_c;

    int rc_m = ff_write_file_atomic(main_path, main_buf, main_len, 0, err_buf, err_cap);
    if (rc_m != 0) {
        ff_rollback_file(corr_path);
        return rc_m;
    }
    return 0;
}

/* =========================================================================
 * Standard RIFF/WAVE PCM Encoder (for --restore ... -o out.wav)
 * ========================================================================= */
int ffds_encode_wav(const AudioInput *a, uint8_t **out_buf, size_t *out_len, char *err_buf, size_t err_cap) {
    *out_buf = NULL; *out_len = 0;
    if (!a || !a->pcm || a->frames <= 0 || (a->bits != 16 && a->bits != 24) || (a->channels != 1 && a->channels != 2)) {
        snprintf(err_buf, err_cap, "Invalid PCM geometry for WAV export");
        return 3;
    }
    uint64_t bps = (uint64_t)(a->bits / 8);
    uint64_t data_bytes = (uint64_t)(uint32_t)a->frames * (uint64_t)a->channels * bps;
    uint64_t pad = data_bytes & 1u;
    if (data_bytes + pad + 36u > 0xFFFFFFFFu) {
        snprintf(err_buf, err_cap, "WAV output exceeds 4 GiB RIFF limit; restore to .flac instead");
        return 3;
    }
    size_t tot = (size_t)(44u + data_bytes + pad);
    uint8_t *buf = (uint8_t *)malloc(tot);
    if (!buf) { snprintf(err_buf, err_cap, "Out of memory building WAV"); return 4; }

    memcpy(buf, "RIFF", 4);
    wr32le(buf + 4, (uint32_t)(36u + data_bytes + pad));
    memcpy(buf + 8, "WAVEfmt ", 8);
    wr32le(buf + 16, 16u);
    wr16le(buf + 20, 1u); /* PCM */
    wr16le(buf + 22, (uint16_t)a->channels);
    wr32le(buf + 24, (uint32_t)a->sample_rate);
    wr32le(buf + 28, (uint32_t)((uint64_t)a->sample_rate * (uint64_t)a->channels * bps));
    wr16le(buf + 32, (uint16_t)((uint64_t)a->channels * bps));
    wr16le(buf + 34, (uint16_t)a->bits);
    memcpy(buf + 36, "data", 4);
    wr32le(buf + 40, (uint32_t)data_bytes);

    uint8_t *p = buf + 44;
    size_t total_samps = (size_t)a->frames * (size_t)a->channels;
    if (bps == 2) {
        for (size_t i = 0; i < total_samps; i++) {
            uint32_t u = (uint32_t)a->pcm[i];
            *p++ = (uint8_t)(u & 0xFFu);
            *p++ = (uint8_t)((u >> 8) & 0xFFu);
        }
    } else {
        for (size_t i = 0; i < total_samps; i++) {
            uint32_t u = (uint32_t)a->pcm[i];
            *p++ = (uint8_t)(u & 0xFFu);
            *p++ = (uint8_t)((u >> 8) & 0xFFu);
            *p++ = (uint8_t)((u >> 16) & 0xFFu);
        }
    }
    if (pad) *p++ = 0;
    *out_buf = buf;
    *out_len = tot;
    return 0;
}
