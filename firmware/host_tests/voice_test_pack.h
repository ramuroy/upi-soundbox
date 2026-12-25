/*
 * voice_test_pack.h - a voice-pack WRITER for the host tests only.
 *
 * The device never writes a pack; packs are made on a PC by
 * firmware/tools/voicepack.py. This second, independent writer lets the C
 * tests make packs in memory (good ones and broken ones) and lets the
 * Python test check that a pack written in C is accepted by the tool.
 * It follows the layout in sb_voicepack.h.
 */
#ifndef VOICE_TEST_PACK_H
#define VOICE_TEST_PACK_H

#include "sb_voicepack.h"
#include "test_sha256.h"

#include <string.h>

typedef struct {
    uint32_t id;
    const uint8_t *pcm;
    uint32_t len;
} vtp_clip_t;

static inline void vtp_put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void vtp_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline uint32_t vtp_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* The sb_sha256_fn the tests hand to sb_voicepack_open(). */
static inline bool vtp_sha(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    if (ctx != NULL) {
        (*(unsigned long *)ctx)++; /* counts calls, for tests that care */
    }
    test_sha256(data, len, out);
    return true;
}

/*
 * A SHA-256 that reports failure although it wrote the right digest (a
 * hardware fault flagged late, say). The pack must still be refused: the
 * return value counts, not only the bytes.
 */
static inline bool vtp_sha_broken(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    (void)ctx;
    test_sha256(data, len, out);
    return false;
}

/* A SHA-256 that reports failure and writes nothing useful. */
static inline bool vtp_sha_dead(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    (void)ctx;
    (void)data;
    (void)len;
    memset(out, 0, 32);
    return false;
}

/* Put the right hash at the end of a pack of the given total size. */
static inline void vtp_rehash(uint8_t *pack, size_t total)
{
    test_sha256(pack, total - SB_VOICEPACK_HASH_SIZE, pack + total - SB_VOICEPACK_HASH_SIZE);
}

/* Size of the pack vtp_build() would write. */
static inline size_t vtp_size(const vtp_clip_t *clips, uint32_t n, size_t meta_len)
{
    size_t total = SB_VOICEPACK_HEADER_SIZE + (size_t)n * SB_VOICEPACK_INDEX_ENTRY_SIZE +
                   ((meta_len + 3u) & ~(size_t)3u) + SB_VOICEPACK_HASH_SIZE;
    uint32_t i;

    for (i = 0; i < n; i++) {
        total += clips[i].len;
    }
    return total;
}

/*
 * Write a pack. The clips are written in the order given (the caller passes
 * them in ascending ID order to get a valid pack). Returns the total size,
 * or 0 if it does not fit in cap.
 */
static inline size_t vtp_build(uint8_t *out, size_t cap, const vtp_clip_t *clips, uint32_t n,
                               const char *meta, uint16_t flags, uint32_t pack_version)
{
    size_t meta_len = meta != NULL ? strlen(meta) : 0u;
    size_t meta_padded = (meta_len + 3u) & ~(size_t)3u;
    size_t total = vtp_size(clips, n, meta_len);
    uint8_t *index = out + SB_VOICEPACK_HEADER_SIZE;
    uint8_t *meta_at = index + (size_t)n * SB_VOICEPACK_INDEX_ENTRY_SIZE;
    uint8_t *data = meta_at + meta_padded;
    uint32_t offset = 0;
    uint32_t i;

    if (total > cap) {
        return 0;
    }
    memset(out, 0, total);
    memcpy(out, "SBVP", 4);
    vtp_put16(out + 4, SB_VOICEPACK_FORMAT_VERSION);
    vtp_put16(out + 6, SB_VOICEPACK_HEADER_SIZE);
    vtp_put32(out + 8, (uint32_t)total);
    vtp_put32(out + 12, SB_VOICEPACK_SAMPLE_RATE);
    out[16] = (uint8_t)SB_VOICEPACK_BITS;
    out[17] = (uint8_t)SB_VOICEPACK_CHANNELS;
    vtp_put16(out + 18, flags);
    vtp_put32(out + 20, pack_version);
    vtp_put32(out + 24, n);
    vtp_put32(out + 28, (uint32_t)meta_len);
    if (meta_len > 0u) {
        memcpy(meta_at, meta, meta_len);
    }
    for (i = 0; i < n; i++) {
        uint8_t *e = index + (size_t)i * SB_VOICEPACK_INDEX_ENTRY_SIZE;
        vtp_put32(e, clips[i].id);
        vtp_put32(e + 4, offset);
        vtp_put32(e + 8, clips[i].len);
        memcpy(data + offset, clips[i].pcm, clips[i].len);
        offset += clips[i].len;
    }
    vtp_put32(out + 32, offset);
    vtp_rehash(out, total);
    return total;
}

static inline const char *vtp_status_name(sb_voicepack_status_t st)
{
    switch (st) {
    case SB_VOICEPACK_OK: return "OK";
    case SB_VOICEPACK_ERR_ARG: return "ERR_ARG";
    case SB_VOICEPACK_ERR_TOO_SHORT: return "ERR_TOO_SHORT";
    case SB_VOICEPACK_ERR_MAGIC: return "ERR_MAGIC";
    case SB_VOICEPACK_ERR_VERSION: return "ERR_VERSION";
    case SB_VOICEPACK_ERR_HEADER: return "ERR_HEADER";
    case SB_VOICEPACK_ERR_AUDIO: return "ERR_AUDIO";
    case SB_VOICEPACK_ERR_SIZE: return "ERR_SIZE";
    case SB_VOICEPACK_ERR_INDEX: return "ERR_INDEX";
    case SB_VOICEPACK_ERR_META: return "ERR_META";
    case SB_VOICEPACK_ERR_HASH: return "ERR_HASH";
    default: return "?";
    }
}

#endif /* VOICE_TEST_PACK_H */
