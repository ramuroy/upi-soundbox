/*
 * sb_voicepack.c - voice-pack reader. The layout is in sb_voicepack.h.
 *
 * Every length is checked before it is used, and sums are done in 64 bits
 * so they cannot wrap. Fields are read byte by byte: no struct is laid over
 * the buffer, so alignment and byte order of the CPU do not matter.
 */
#include "sb_voicepack.h"

#include <string.h>

/* Header field offsets. */
#define OFF_MAGIC 0u
#define OFF_VERSION 4u
#define OFF_HEADER_SIZE 6u
#define OFF_TOTAL_SIZE 8u
#define OFF_SAMPLE_RATE 12u
#define OFF_BITS 16u
#define OFF_CHANNELS 17u
#define OFF_FLAGS 18u
#define OFF_PACK_VERSION 20u
#define OFF_CLIP_COUNT 24u
#define OFF_META_LENGTH 28u
#define OFF_DATA_LENGTH 32u
#define OFF_RESERVED 36u

#define KNOWN_FLAGS SB_VOICEPACK_FLAG_PLACEHOLDER
#define MAX_CLIP_ID 65535u

_Static_assert(OFF_RESERVED < SB_VOICEPACK_HEADER_SIZE, "the header fields fit the header");
_Static_assert(SB_VOICEPACK_HEADER_SIZE % 4u == 0u && SB_VOICEPACK_INDEX_ENTRY_SIZE % 4u == 0u,
               "the data area must start at a multiple of 4");

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static bool all_zero(const uint8_t *p, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (p[i] != 0u) {
            return false;
        }
    }
    return true;
}

/*
 * Clean metadata text: well-formed UTF-8 (shortest form, no surrogates,
 * nothing above U+10FFFF) and no control character except line feed.
 */
static bool meta_text_ok(const uint8_t *p, size_t n)
{
    size_t i = 0;

    while (i < n) {
        uint8_t c = p[i++];
        size_t need;
        uint8_t lo = 0x80u;
        uint8_t hi = 0xBFu;

        if (c < 0x80u) {
            if ((c < 0x20u && c != (uint8_t)'\n') || c == 0x7Fu) {
                return false;
            }
            continue;
        }
        if (c >= 0xC2u && c <= 0xDFu) {
            need = 1;
        } else if (c >= 0xE0u && c <= 0xEFu) {
            need = 2;
            if (c == 0xE0u) {
                lo = 0xA0u;
            } else if (c == 0xEDu) {
                hi = 0x9Fu;
            }
        } else if (c >= 0xF0u && c <= 0xF4u) {
            need = 3;
            if (c == 0xF0u) {
                lo = 0x90u;
            } else if (c == 0xF4u) {
                hi = 0x8Fu;
            }
        } else {
            return false;
        }
        if (n - i < need) {
            return false;
        }
        while (need > 0u) {
            if (p[i] < lo || p[i] > hi) {
                return false;
            }
            lo = 0x80u;
            hi = 0xBFu;
            i++;
            need--;
        }
    }
    return true;
}

/*
 * The index rules: IDs strictly ascending, lengths even and not zero, and
 * each clip starting exactly where the one before ended, with the last one
 * ending at the end of the data area.
 */
static bool index_ok(const uint8_t *index, uint32_t count, uint32_t data_length)
{
    uint32_t prev_id = 0;
    uint32_t expect = 0; /* always <= data_length */
    uint32_t i;

    for (i = 0; i < count; i++) {
        const uint8_t *e = index + (size_t)i * SB_VOICEPACK_INDEX_ENTRY_SIZE;
        uint32_t id = rd32(e);
        uint32_t offset = rd32(e + 4);
        uint32_t length = rd32(e + 8);

        if (id == 0u || id > MAX_CLIP_ID || id <= prev_id) {
            return false;
        }
        if (length == 0u || length % 2u != 0u) {
            return false;
        }
        if (offset != expect || length > data_length - expect) {
            return false;
        }
        expect += length; /* cannot wrap: length <= data_length - expect */
        prev_id = id;
    }
    return expect == data_length;
}

sb_voicepack_status_t sb_voicepack_open(sb_voicepack_t *pack, const uint8_t *buf, size_t cap,
                                        sb_sha256_fn sha256, void *sha_ctx)
{
    static const uint8_t magic[4] = { 'S', 'B', 'V', 'P' };
    uint8_t digest[SB_VOICEPACK_HASH_SIZE];
    uint32_t total, count, meta_len, data_len;
    uint16_t flags;
    uint64_t meta_padded, hashed, want_total;
    const uint8_t *index, *meta, *data, *hash;

    if (pack != NULL) {
        memset(pack, 0, sizeof *pack);
    }
    if (pack == NULL || buf == NULL || sha256 == NULL) {
        return SB_VOICEPACK_ERR_ARG;
    }
    if (cap < SB_VOICEPACK_MIN_SIZE) {
        return SB_VOICEPACK_ERR_TOO_SHORT;
    }
    /* From here the 64 header bytes are readable. */
    if (memcmp(buf + OFF_MAGIC, magic, sizeof magic) != 0) {
        return SB_VOICEPACK_ERR_MAGIC;
    }
    if (rd16(buf + OFF_VERSION) != SB_VOICEPACK_FORMAT_VERSION) {
        return SB_VOICEPACK_ERR_VERSION;
    }
    if (rd16(buf + OFF_HEADER_SIZE) != SB_VOICEPACK_HEADER_SIZE) {
        return SB_VOICEPACK_ERR_HEADER;
    }
    if (!all_zero(buf + OFF_RESERVED, SB_VOICEPACK_HEADER_SIZE - OFF_RESERVED)) {
        return SB_VOICEPACK_ERR_HEADER;
    }
    if (rd32(buf + OFF_SAMPLE_RATE) != SB_VOICEPACK_SAMPLE_RATE ||
        buf[OFF_BITS] != SB_VOICEPACK_BITS || buf[OFF_CHANNELS] != SB_VOICEPACK_CHANNELS) {
        return SB_VOICEPACK_ERR_AUDIO;
    }
    flags = rd16(buf + OFF_FLAGS);
    if ((flags & (uint16_t)~KNOWN_FLAGS) != 0u) {
        return SB_VOICEPACK_ERR_HEADER;
    }
    total = rd32(buf + OFF_TOTAL_SIZE);
    count = rd32(buf + OFF_CLIP_COUNT);
    meta_len = rd32(buf + OFF_META_LENGTH);
    data_len = rd32(buf + OFF_DATA_LENGTH);
    if (count == 0u || count > SB_VOICEPACK_MAX_CLIPS || meta_len > SB_VOICEPACK_MAX_META) {
        return SB_VOICEPACK_ERR_HEADER;
    }
    if (data_len == 0u || data_len % 2u != 0u) {
        return SB_VOICEPACK_ERR_HEADER;
    }
    /* 64-bit sums of 32-bit fields: no wrap is possible. */
    meta_padded = ((uint64_t)meta_len + 3u) & ~(uint64_t)3u;
    hashed = (uint64_t)SB_VOICEPACK_HEADER_SIZE +
             (uint64_t)count * SB_VOICEPACK_INDEX_ENTRY_SIZE + meta_padded + (uint64_t)data_len;
    want_total = hashed + SB_VOICEPACK_HASH_SIZE;
    if ((uint64_t)total != want_total || want_total > (uint64_t)cap) {
        return SB_VOICEPACK_ERR_SIZE;
    }
    /* total <= cap, so every offset below is inside the buffer and fits size_t. */
    index = buf + SB_VOICEPACK_HEADER_SIZE;
    meta = index + (size_t)count * SB_VOICEPACK_INDEX_ENTRY_SIZE;
    data = meta + (size_t)meta_padded;
    hash = data + data_len;

    if (!index_ok(index, count, data_len)) {
        return SB_VOICEPACK_ERR_INDEX;
    }
    if (!meta_text_ok(meta, meta_len) ||
        !all_zero(meta + meta_len, (size_t)meta_padded - meta_len)) {
        return SB_VOICEPACK_ERR_META;
    }
    memset(digest, 0, sizeof digest);
    if (!sha256(sha_ctx, buf, (size_t)hashed, digest) ||
        memcmp(digest, hash, SB_VOICEPACK_HASH_SIZE) != 0) {
        return SB_VOICEPACK_ERR_HASH;
    }

    pack->base = buf;
    pack->index = index;
    pack->meta = meta;
    pack->data = data;
    pack->sha256 = hash;
    pack->total_size = total;
    pack->clip_count = count;
    pack->meta_length = meta_len;
    pack->data_length = data_len;
    pack->pack_version = rd32(buf + OFF_PACK_VERSION);
    pack->flags = flags;
    return SB_VOICEPACK_OK;
}

static bool is_open(const sb_voicepack_t *pack)
{
    return pack != NULL && pack->base != NULL;
}

bool sb_voicepack_is_placeholder(const sb_voicepack_t *pack)
{
    return is_open(pack) && (pack->flags & SB_VOICEPACK_FLAG_PLACEHOLDER) != 0u;
}

bool sb_voicepack_entry(const sb_voicepack_t *pack, uint32_t i, sb_clip_id_t *id,
                        const uint8_t **pcm, uint32_t *bytes)
{
    const uint8_t *e;

    if (id != NULL) {
        *id = SB_CLIP_NONE;
    }
    if (pcm != NULL) {
        *pcm = NULL;
    }
    if (bytes != NULL) {
        *bytes = 0;
    }
    if (!is_open(pack) || i >= pack->clip_count) {
        return false;
    }
    /* The index was checked when the pack was opened: the ID fits 16 bits
     * and offset + length lies inside the data area. */
    e = pack->index + (size_t)i * SB_VOICEPACK_INDEX_ENTRY_SIZE;
    if (id != NULL) {
        *id = (sb_clip_id_t)rd32(e);
    }
    if (pcm != NULL) {
        *pcm = pack->data + rd32(e + 4);
    }
    if (bytes != NULL) {
        *bytes = rd32(e + 8);
    }
    return true;
}

bool sb_voicepack_find(const sb_voicepack_t *pack, sb_clip_id_t id, const uint8_t **pcm,
                       uint32_t *bytes)
{
    uint32_t lo = 0;
    uint32_t hi;

    if (pcm != NULL) {
        *pcm = NULL;
    }
    if (bytes != NULL) {
        *bytes = 0;
    }
    if (!is_open(pack) || id == SB_CLIP_NONE) {
        return false;
    }
    hi = pack->clip_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2u;
        uint32_t mid_id = rd32(pack->index + (size_t)mid * SB_VOICEPACK_INDEX_ENTRY_SIZE);

        if (mid_id == id) {
            return sb_voicepack_entry(pack, mid, NULL, pcm, bytes);
        }
        if (mid_id < id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return false;
}

bool sb_voicepack_has_all(const sb_voicepack_t *pack, const sb_clip_id_t *ids, size_t n)
{
    size_t i;

    if (n == 0u) {
        return true;
    }
    if (ids == NULL) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if (!sb_voicepack_find(pack, ids[i], NULL, NULL)) {
            return false;
        }
    }
    return true;
}

size_t sb_voicepack_missing(const sb_voicepack_t *pack, sb_lang_t lang, sb_clip_id_t *out,
                            size_t cap)
{
    size_t missing = 0;
    size_t i;

    if (lang != SB_LANG_EN && lang != SB_LANG_HI) {
        return 0;
    }
    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        const sb_voice_clip_t *c = &sb_voice_clips[i];

        if (c->lang != (uint8_t)lang || sb_voicepack_find(pack, c->id, NULL, NULL)) {
            continue;
        }
        if (out != NULL && missing < cap) {
            out[missing] = c->id;
        }
        missing++;
    }
    return missing;
}

bool sb_voicepack_meta_get(const sb_voicepack_t *pack, const char *key, char *out, size_t cap)
{
    size_t key_len;
    size_t pos = 0;

    if (out == NULL || cap == 0u) {
        return false;
    }
    out[0] = '\0';
    if (!is_open(pack) || key == NULL) {
        return false;
    }
    key_len = strlen(key);
    if (key_len == 0u) {
        return false;
    }
    /* Walk the lines. pos is always <= meta_length. */
    while (pos < pack->meta_length) {
        const uint8_t *line = pack->meta + pos;
        size_t left = pack->meta_length - pos;
        size_t line_len = 0;

        while (line_len < left && line[line_len] != (uint8_t)'\n') {
            line_len++;
        }
        if (line_len > key_len && line[key_len] == (uint8_t)'=' &&
            memcmp(line, key, key_len) == 0) {
            size_t value_len = line_len - key_len - 1u;

            if (value_len >= cap) {
                return false;
            }
            memcpy(out, line + key_len + 1u, value_len);
            out[value_len] = '\0';
            return true;
        }
        pos += line_len;
        if (pos < pack->meta_length) {
            pos++; /* the line feed */
        }
    }
    return false;
}
