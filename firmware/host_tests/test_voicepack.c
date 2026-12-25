/*
 * test_voicepack.c - the voice-pack reader, sb_voicepack_open() and friends.
 *
 * Packs are made in memory with the test-only writer in voice_test_pack.h.
 * Wherever a pack is handed to the reader to be REFUSED, it sits in a heap
 * block of exactly its own size, so that under AddressSanitizer a read even
 * one byte past the pack (or past a truncated pack) stops the test.
 */
#include "sb_test.h"
#include "sb_voicepack.h"
#include "test_sha256.h"
#include "voice_test_pack.h"

#include <stdlib.h>

/* ---- a small good pack ---------------------------------------------- */

#define SMALL_CLIPS 4u
static const char SMALL_META[] = "label=Test voice\nvoice=nobody\nempty=\n"; /* 37 bytes */

static uint8_t small_pcm[SMALL_CLIPS][40];
static const uint32_t small_len[SMALL_CLIPS] = { 2, 10, 40, 6 };
static const uint32_t small_id[SMALL_CLIPS] = { SB_CLIP_EN_1, SB_CLIP_EN_RUPEE, SB_CLIP_HI_25,
                                                60000 };

static uint8_t small_pack[512];
static size_t small_total;

/* Offsets inside the small pack. */
#define IDX(i) (SB_VOICEPACK_HEADER_SIZE + (i) * SB_VOICEPACK_INDEX_ENTRY_SIZE)
#define SMALL_META_AT IDX(SMALL_CLIPS)
#define SMALL_META_LEN (sizeof SMALL_META - 1u)
#define SMALL_META_PADDED ((SMALL_META_LEN + 3u) & ~(size_t)3u)
#define SMALL_DATA_AT (SMALL_META_AT + SMALL_META_PADDED)

static void make_small(void)
{
    vtp_clip_t clips[SMALL_CLIPS];
    uint32_t c, k;

    for (c = 0; c < SMALL_CLIPS; c++) {
        for (k = 0; k < small_len[c]; k++) {
            small_pcm[c][k] = (uint8_t)(0x10u * (c + 1u) + k);
        }
        clips[c].id = small_id[c];
        clips[c].pcm = small_pcm[c];
        clips[c].len = small_len[c];
    }
    small_total = vtp_build(small_pack, sizeof small_pack, clips, SMALL_CLIPS, SMALL_META,
                            SB_VOICEPACK_FLAG_PLACEHOLDER, 7);
}

/* Open a copy that lives in a heap block of exactly len bytes. */
static sb_voicepack_status_t open_exact(const uint8_t *bytes, size_t len, size_t cap)
{
    uint8_t *copy = malloc(len > 0 ? len : 1u);
    sb_voicepack_t pack;
    sb_voicepack_status_t st;

    if (copy == NULL) {
        return SB_VOICEPACK_ERR_ARG;
    }
    if (len > 0) {
        memcpy(copy, bytes, len);
    }
    st = sb_voicepack_open(&pack, copy, cap, vtp_sha, NULL);
    if (st != SB_VOICEPACK_OK && pack.base != NULL) {
        st = SB_VOICEPACK_ERR_ARG; /* a refused pack must be left closed */
        SB_FAIL("a refused pack was left open");
    }
    free(copy);
    return st;
}

/* The small pack with one change made by `edit`, hash put right again. */
typedef void (*edit_fn)(uint8_t *p);

static sb_voicepack_status_t open_edited(edit_fn edit)
{
    uint8_t copy[sizeof small_pack];

    memcpy(copy, small_pack, small_total);
    edit(copy);
    vtp_rehash(copy, small_total);
    return open_exact(copy, small_total, small_total);
}

/*
 * After a successful open: walk everything the API can reach and touch
 * every byte, so the sanitizer sees any pointer that leaves the pack.
 * Returns a checksum so the reads cannot be optimised away.
 */
static unsigned long walk(const sb_voicepack_t *pack, const uint8_t *buf, size_t total)
{
    unsigned long sum = 0;
    uint32_t i, k;
    uint32_t covered = 0;
    uint32_t prev = 0;
    char value[64];

    SB_CHECK(pack->base == buf);
    SB_CHECK_EQ_U(pack->total_size, total);
    SB_CHECK(pack->index == buf + SB_VOICEPACK_HEADER_SIZE);
    SB_CHECK(pack->data + pack->data_length == pack->sha256);
    SB_CHECK(pack->sha256 + SB_VOICEPACK_HASH_SIZE == buf + total);
    SB_CHECK(pack->meta + ((pack->meta_length + 3u) & ~3u) == pack->data);
    SB_CHECK((size_t)(pack->data - buf) % 4u == 0u);
    for (i = 0; i < pack->clip_count; i++) {
        sb_clip_id_t id = 0;
        const uint8_t *pcm = NULL;
        const uint8_t *pcm2 = NULL;
        uint32_t bytes = 0;
        uint32_t bytes2 = 0;

        if (!SB_CHECK(sb_voicepack_entry(pack, i, &id, &pcm, &bytes))) {
            break;
        }
        SB_CHECK(id > prev);
        prev = id;
        SB_CHECK(bytes > 0 && bytes % 2u == 0u);
        SB_CHECK(pcm == pack->data + covered); /* no gap, no overlap */
        covered += bytes;
        for (k = 0; k < bytes; k++) {
            sum += pcm[k];
        }
        SB_CHECK(sb_voicepack_find(pack, id, &pcm2, &bytes2));
        SB_CHECK(pcm2 == pcm && bytes2 == bytes);
    }
    SB_CHECK_EQ_U(covered, pack->data_length);
    SB_CHECK(!sb_voicepack_entry(pack, pack->clip_count, NULL, NULL, NULL));
    for (k = 0; k < pack->meta_length; k++) {
        sum += pack->meta[k];
    }
    (void)sb_voicepack_meta_get(pack, "label", value, sizeof value);
    sum += (unsigned long)sb_voicepack_missing(pack, SB_LANG_EN, NULL, 0);
    return sum;
}

/* ---- the good path -------------------------------------------------- */

SB_TEST(layout_constants)
{
    SB_CHECK_EQ_U(SB_VOICEPACK_HEADER_SIZE, 64);
    SB_CHECK_EQ_U(SB_VOICEPACK_INDEX_ENTRY_SIZE, 12);
    SB_CHECK_EQ_U(SB_VOICEPACK_HASH_SIZE, 32);
    SB_CHECK_EQ_U(SB_VOICEPACK_MIN_SIZE, 64 + 12 + 2 + 32);
    SB_CHECK_EQ_U(SMALL_META_LEN, 37);
    /* 64 header + 4*12 index + 40 padded metadata + 58 data + 32 hash */
    SB_CHECK_EQ_U(small_total, 64 + 48 + 40 + 58 + 32);
}

SB_TEST(a_good_pack_opens_and_every_field_is_right)
{
    sb_voicepack_t pack;
    unsigned long calls = 0;
    uint32_t c;

    SB_REQUIRE(sb_voicepack_open(&pack, small_pack, small_total, vtp_sha, &calls) ==
               SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(calls, 1); /* one pass over the pack, no more */
    SB_CHECK(pack.base == small_pack);
    SB_CHECK_EQ_U(pack.total_size, small_total);
    SB_CHECK_EQ_U(pack.clip_count, SMALL_CLIPS);
    SB_CHECK_EQ_U(pack.meta_length, SMALL_META_LEN);
    SB_CHECK_EQ_U(pack.data_length, 58);
    SB_CHECK_EQ_U(pack.pack_version, 7);
    SB_CHECK_EQ_U(pack.flags, SB_VOICEPACK_FLAG_PLACEHOLDER);
    SB_CHECK(sb_voicepack_is_placeholder(&pack));
    SB_CHECK(pack.index == small_pack + 64);
    SB_CHECK(pack.meta == small_pack + SMALL_META_AT);
    SB_CHECK(pack.data == small_pack + SMALL_DATA_AT);
    SB_CHECK(pack.sha256 == small_pack + small_total - 32);
    SB_CHECK_MEM(pack.meta, SMALL_META, SMALL_META_LEN);

    for (c = 0; c < SMALL_CLIPS; c++) {
        const uint8_t *pcm = NULL;
        uint32_t bytes = 0;
        sb_clip_id_t id = 0;

        SB_REQUIRE(sb_voicepack_find(&pack, (sb_clip_id_t)small_id[c], &pcm, &bytes));
        SB_CHECK_EQ_U(bytes, small_len[c]);
        SB_CHECK_MEM(pcm, small_pcm[c], small_len[c]);
        SB_CHECK(pcm >= pack.data && pcm + bytes <= pack.data + pack.data_length);
        SB_REQUIRE(sb_voicepack_entry(&pack, c, &id, &pcm, &bytes));
        SB_CHECK_EQ_U(id, small_id[c]);
        SB_CHECK_MEM(pcm, small_pcm[c], small_len[c]);
    }
    (void)walk(&pack, small_pack, small_total);
}

SB_TEST(find_misses_cleanly)
{
    sb_voicepack_t pack;
    const uint8_t *pcm = (const uint8_t *)"x";
    uint32_t bytes = 99;
    unsigned id;
    unsigned hits = 0;

    SB_REQUIRE(sb_voicepack_open(&pack, small_pack, small_total, vtp_sha, NULL) ==
               SB_VOICEPACK_OK);
    SB_CHECK(!sb_voicepack_find(&pack, SB_CLIP_EN_2, &pcm, &bytes));
    SB_CHECK(pcm == NULL);
    SB_CHECK_EQ_U(bytes, 0);
    SB_CHECK(!sb_voicepack_find(&pack, SB_CLIP_NONE, &pcm, &bytes));
    SB_CHECK(!sb_voicepack_find(NULL, SB_CLIP_EN_1, &pcm, &bytes));
    SB_CHECK(sb_voicepack_find(&pack, SB_CLIP_EN_1, NULL, NULL)); /* outputs are optional */
    for (id = 0; id <= 0xFFFF; id++) {
        if (sb_voicepack_find(&pack, (sb_clip_id_t)id, NULL, NULL)) {
            hits++;
        }
    }
    SB_CHECK_EQ_U(hits, SMALL_CLIPS);
    SB_CHECK(!sb_voicepack_entry(&pack, SMALL_CLIPS, NULL, &pcm, &bytes));
    SB_CHECK(!sb_voicepack_entry(&pack, 0xFFFFFFFFu, NULL, &pcm, &bytes));
    SB_CHECK(!sb_voicepack_entry(NULL, 0, NULL, &pcm, &bytes));
}

SB_TEST(a_pack_inside_a_larger_buffer_opens)
{
    static uint8_t partition[4096];
    sb_voicepack_t pack;

    memset(partition, 0xFF, sizeof partition); /* erased flash after the pack */
    memcpy(partition, small_pack, small_total);
    SB_REQUIRE(sb_voicepack_open(&pack, partition, sizeof partition, vtp_sha, NULL) ==
               SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(pack.total_size, small_total);
    (void)walk(&pack, partition, small_total);
    /* An erased partition is simply "not a pack". */
    memset(partition, 0xFF, sizeof partition);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, partition, sizeof partition, vtp_sha, NULL),
                  SB_VOICEPACK_ERR_MAGIC);
    memset(partition, 0x00, sizeof partition);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, partition, sizeof partition, vtp_sha, NULL),
                  SB_VOICEPACK_ERR_MAGIC);
}

SB_TEST(the_pack_may_start_at_any_address)
{
    static uint8_t room[sizeof small_pack + 8];
    size_t shift;

    for (shift = 0; shift < 8; shift++) {
        sb_voicepack_t pack;
        memcpy(room + shift, small_pack, small_total);
        SB_REQUIRE(sb_voicepack_open(&pack, room + shift, small_total, vtp_sha, NULL) ==
                   SB_VOICEPACK_OK);
        (void)walk(&pack, room + shift, small_total);
    }
}

SB_TEST(metadata_lookup)
{
    sb_voicepack_t pack;
    char v[32];

    SB_REQUIRE(sb_voicepack_open(&pack, small_pack, small_total, vtp_sha, NULL) ==
               SB_VOICEPACK_OK);
    SB_CHECK(sb_voicepack_meta_get(&pack, "label", v, sizeof v));
    SB_CHECK_STR(v, "Test voice");
    SB_CHECK(sb_voicepack_meta_get(&pack, "voice", v, sizeof v));
    SB_CHECK_STR(v, "nobody");
    SB_CHECK(sb_voicepack_meta_get(&pack, "empty", v, sizeof v));
    SB_CHECK_STR(v, "");
    memset(v, 'x', sizeof v);
    SB_CHECK(!sb_voicepack_meta_get(&pack, "missing", v, sizeof v));
    SB_CHECK_EQ_U((unsigned char)v[0], 0);
    SB_CHECK(!sb_voicepack_meta_get(&pack, "lab", v, sizeof v));    /* a prefix is not a key */
    SB_CHECK(!sb_voicepack_meta_get(&pack, "labels", v, sizeof v)); /* nor is a longer word */
    SB_CHECK(!sb_voicepack_meta_get(&pack, "", v, sizeof v));
    SB_CHECK(!sb_voicepack_meta_get(&pack, "Test voice", v, sizeof v)); /* a value is not a key */
    SB_CHECK(!sb_voicepack_meta_get(&pack, NULL, v, sizeof v));
    SB_CHECK(!sb_voicepack_meta_get(NULL, "label", v, sizeof v));
    SB_CHECK(!sb_voicepack_meta_get(&pack, "label", NULL, 10));
    SB_CHECK(!sb_voicepack_meta_get(&pack, "label", v, 0));
    /* "Test voice" is 10 characters: 11 bytes fit it, 10 do not. */
    memset(v, 'x', sizeof v);
    SB_CHECK(!sb_voicepack_meta_get(&pack, "label", v, 10));
    SB_CHECK_EQ_U((unsigned char)v[0], 0);
    SB_CHECK_EQ_U((unsigned char)v[1], 'x');
    SB_CHECK(sb_voicepack_meta_get(&pack, "label", v, 11));
    SB_CHECK_STR(v, "Test voice");
    SB_CHECK_EQ_U((unsigned char)v[11], 'x');
}

SB_TEST(a_pack_without_metadata_and_without_the_placeholder_flag)
{
    static uint8_t buf[256];
    static const uint8_t pcm[4] = { 1, 2, 3, 4 };
    vtp_clip_t clip = { SB_CLIP_EN_1, pcm, 4 };
    sb_voicepack_t pack;
    char v[8];
    size_t total = vtp_build(buf, sizeof buf, &clip, 1, NULL, 0, 0);

    SB_CHECK_EQ_U(total, 64 + 12 + 4 + 32);
    SB_REQUIRE(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    SB_CHECK(!sb_voicepack_is_placeholder(&pack));
    SB_CHECK_EQ_U(pack.meta_length, 0);
    SB_CHECK(!sb_voicepack_meta_get(&pack, "label", v, sizeof v));
    (void)walk(&pack, buf, total);
    /* The smallest pack there can be: one sample. */
    clip.len = 2;
    total = vtp_build(buf, sizeof buf, &clip, 1, NULL, 0, 0);
    SB_CHECK_EQ_U(total, SB_VOICEPACK_MIN_SIZE);
    SB_CHECK_EQ_I(open_exact(buf, total, total), SB_VOICEPACK_OK);
}

SB_TEST(metadata_of_every_padding_length)
{
    static const char *const metas[] = { "a=1\n", "a=12\n", "a=123\n", "a=1234\n", "a=12345\n" };
    static const uint8_t pcm[2] = { 9, 9 };
    vtp_clip_t clip = { SB_CLIP_HI_1, pcm, 2 };
    size_t i;

    for (i = 0; i < sizeof metas / sizeof metas[0]; i++) {
        uint8_t buf[256];
        sb_voicepack_t pack;
        char v[16];
        size_t total = vtp_build(buf, sizeof buf, &clip, 1, metas[i], 0, 0);

        SB_REQUIRE(total > 0);
        SB_REQUIRE(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
        SB_CHECK(sb_voicepack_meta_get(&pack, "a", v, sizeof v));
        SB_CHECK_EQ_U(strlen(v), i + 1u);
        (void)walk(&pack, buf, total);
        SB_CHECK_EQ_I(open_exact(buf, total, total), SB_VOICEPACK_OK);
    }
}

/*
 * The metadata must be valid text on its own. Here it has no padding (its
 * length is a multiple of 4) and ends in the first byte of a UTF-8
 * sequence whose remaining bytes are the first PCM bytes. A reader that
 * ran past the end of the metadata would see a complete character.
 */
SB_TEST(metadata_may_not_borrow_bytes_from_the_data)
{
    static const struct {
        uint8_t last;
        uint8_t pcm[4];
    } cases[] = {
        { 0xC3, { 0xA9, 0x00, 0x00, 0x00 } }, /* U+00E9 split 1 + 1 */
        { 0xE0, { 0xA4, 0xB9, 0x00, 0x00 } }, /* U+0939 split 1 + 2 */
        { 0xF0, { 0x9F, 0x98, 0x80, 0x00 } }, /* U+1F600 split 1 + 3 */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint8_t buf[256];
        char meta[9] = "ab=1234\n";
        vtp_clip_t clip = { SB_CLIP_EN_1, cases[i].pcm, 4 };
        sb_voicepack_t pack;
        size_t total;

        /* First with clean metadata: the pack is good. */
        total = vtp_build(buf, sizeof buf, &clip, 1, meta, 0, 0);
        SB_REQUIRE(total == 64 + 12 + 8 + 4 + 32);
        SB_CHECK_EQ_I(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL), SB_VOICEPACK_OK);
        /* Then with the last metadata byte opening a sequence. */
        meta[7] = (char)cases[i].last;
        total = vtp_build(buf, sizeof buf, &clip, 1, meta, 0, 0);
        SB_CHECK_EQ_I(open_exact(buf, total, total), SB_VOICEPACK_ERR_META);
    }
}

SB_TEST(bad_arguments)
{
    sb_voicepack_t pack;

    memset(&pack, 0xEE, sizeof pack);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, NULL, 100, vtp_sha, NULL), SB_VOICEPACK_ERR_ARG);
    SB_CHECK(pack.base == NULL);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, small_pack, small_total, NULL, NULL),
                  SB_VOICEPACK_ERR_ARG);
    SB_CHECK_EQ_I(sb_voicepack_open(NULL, small_pack, small_total, vtp_sha, NULL),
                  SB_VOICEPACK_ERR_ARG);
    SB_CHECK(!sb_voicepack_is_placeholder(NULL));
    memset(&pack, 0, sizeof pack);
    SB_CHECK(!sb_voicepack_is_placeholder(&pack));
    SB_CHECK(!sb_voicepack_find(&pack, SB_CLIP_EN_1, NULL, NULL)); /* a closed pack */
}

/* ---- every rule, broken one at a time (hash put right each time) ---- */

static void e_magic(uint8_t *p) { p[3] = 'Q'; }
static void e_magic_case(uint8_t *p) { p[0] = 's'; }
static void e_version_0(uint8_t *p) { vtp_put16(p + 4, 0); }
static void e_version_2(uint8_t *p) { vtp_put16(p + 4, 2); }
static void e_version_hi(uint8_t *p) { p[5] = 1; }
static void e_header_size_small(uint8_t *p) { vtp_put16(p + 6, 60); }
static void e_header_size_big(uint8_t *p) { vtp_put16(p + 6, 68); }
static void e_reserved_first(uint8_t *p) { p[36] = 1; }
static void e_reserved_last(uint8_t *p) { p[63] = 0x80; }
static void e_rate_8k(uint8_t *p) { vtp_put32(p + 12, 8000); }
static void e_rate_44k(uint8_t *p) { vtp_put32(p + 12, 44100); }
static void e_bits_8(uint8_t *p) { p[16] = 8; }
static void e_bits_24(uint8_t *p) { p[16] = 24; }
static void e_channels_2(uint8_t *p) { p[17] = 2; }
static void e_channels_0(uint8_t *p) { p[17] = 0; }
static void e_flag_unknown(uint8_t *p) { vtp_put16(p + 18, 0x0002); }
static void e_flag_high(uint8_t *p) { vtp_put16(p + 18, 0x8001); }
static void e_count_0(uint8_t *p) { vtp_put32(p + 24, 0); }
static void e_count_over(uint8_t *p) { vtp_put32(p + 24, SB_VOICEPACK_MAX_CLIPS + 1u); }
static void e_count_huge(uint8_t *p) { vtp_put32(p + 24, 0xFFFFFFFFu); }
static void e_count_less(uint8_t *p) { vtp_put32(p + 24, SMALL_CLIPS - 1u); }
static void e_count_more(uint8_t *p) { vtp_put32(p + 24, SMALL_CLIPS + 1u); }
static void e_meta_over(uint8_t *p) { vtp_put32(p + 28, SB_VOICEPACK_MAX_META + 1u); }
static void e_meta_huge(uint8_t *p) { vtp_put32(p + 28, 0xFFFFFFFFu); }
static void e_meta_shorter(uint8_t *p) { vtp_put32(p + 28, 32); } /* padded size changes */
static void e_meta_longer(uint8_t *p) { vtp_put32(p + 28, 41); }
static void e_data_0(uint8_t *p) { vtp_put32(p + 32, 0); }
static void e_data_odd(uint8_t *p) { vtp_put32(p + 32, 57); }
static void e_data_less(uint8_t *p) { vtp_put32(p + 32, 56); }
static void e_data_more(uint8_t *p) { vtp_put32(p + 32, 60); }
static void e_data_huge(uint8_t *p) { vtp_put32(p + 32, 0xFFFFFFFEu); }
static void e_total_less(uint8_t *p) { vtp_put32(p + 8, (uint32_t)small_total - 1u); }
static void e_total_more(uint8_t *p) { vtp_put32(p + 8, (uint32_t)small_total + 1u); }
static void e_total_0(uint8_t *p) { vtp_put32(p + 8, 0); }
static void e_total_huge(uint8_t *p) { vtp_put32(p + 8, 0xFFFFFFFFu); }

static void e_id_0(uint8_t *p) { vtp_put32(p + IDX(0), 0); }
static void e_id_over(uint8_t *p) { vtp_put32(p + IDX(3), 65536); }
static void e_id_huge(uint8_t *p) { vtp_put32(p + IDX(3), 0xFFFFFFFFu); }
static void e_id_dup(uint8_t *p) { vtp_put32(p + IDX(1), SB_CLIP_EN_1); }
static void e_id_descending(uint8_t *p)
{
    vtp_put32(p + IDX(1), SB_CLIP_HI_25);
    vtp_put32(p + IDX(2), SB_CLIP_EN_RUPEE);
}
static void e_len_0(uint8_t *p) { vtp_put32(p + IDX(1) + 8, 0); }
static void e_len_odd(uint8_t *p) { vtp_put32(p + IDX(1) + 8, 9); }
static void e_len_short(uint8_t *p) { vtp_put32(p + IDX(1) + 8, 8); }      /* leaves a gap */
static void e_len_long(uint8_t *p) { vtp_put32(p + IDX(1) + 8, 12); }      /* overlaps the next */
static void e_len_huge(uint8_t *p) { vtp_put32(p + IDX(1) + 8, 0xFFFFFFFEu); }
static void e_len_wraps(uint8_t *p) { vtp_put32(p + IDX(3) + 8, 0xFFFFFFFEu - 50u); }
static void e_len_wraps_back_into_step(uint8_t *p)
{
    /* Clip 1 claims almost 4 GB, so that offset + length wraps round to 0;
     * the clips after it then follow on "correctly" from 0 and end exactly
     * at the end of the data. Only the per-clip bound catches this. */
    vtp_put32(p + IDX(1) + 8, 0xFFFFFFFEu);     /* 2 + 0xFFFFFFFE = 2^32 */
    vtp_put32(p + IDX(2) + 4, 0);
    vtp_put32(p + IDX(2) + 8, 40);
    vtp_put32(p + IDX(3) + 4, 40);
    vtp_put32(p + IDX(3) + 8, 18);
}
static void e_two_odd_lengths(uint8_t *p)
{
    /* 9 + 41 covers the same 50 bytes as 10 + 40: no gap, no overlap, the
     * total is still even. Only the "even length" rule catches it. */
    vtp_put32(p + IDX(1) + 8, 9);
    vtp_put32(p + IDX(2) + 4, 11);
    vtp_put32(p + IDX(2) + 8, 41);
}
static void e_last_short(uint8_t *p) { vtp_put32(p + IDX(3) + 8, 4); }     /* tail not covered */
static void e_last_long(uint8_t *p) { vtp_put32(p + IDX(3) + 8, 8); }      /* past the data */
static void e_off_first(uint8_t *p) { vtp_put32(p + IDX(0) + 4, 2); }
static void e_off_gap(uint8_t *p) { vtp_put32(p + IDX(2) + 4, 14); }
static void e_off_overlap(uint8_t *p) { vtp_put32(p + IDX(2) + 4, 10); }
static void e_off_same(uint8_t *p) { vtp_put32(p + IDX(1) + 4, 0); }       /* two clips, one place */
static void e_off_odd(uint8_t *p) { vtp_put32(p + IDX(1) + 4, 3); }
static void e_off_huge(uint8_t *p) { vtp_put32(p + IDX(1) + 4, 0xFFFFFFF0u); }
static void e_off_past(uint8_t *p) { vtp_put32(p + IDX(3) + 4, 58); }
static void e_off_into_hash(uint8_t *p) { vtp_put32(p + IDX(3) + 4, 70); }
static void e_off_wraps_to_start(uint8_t *p)
{
    /* offset + length wraps round 2^32 to a small number */
    vtp_put32(p + IDX(3) + 4, 0xFFFFFFFCu);
    vtp_put32(p + IDX(3) + 8, 10);
}

static void e_meta_nul(uint8_t *p) { p[SMALL_META_AT + 3] = 0; }
static void e_meta_tab(uint8_t *p) { p[SMALL_META_AT + 3] = '\t'; }
static void e_meta_cr(uint8_t *p) { p[SMALL_META_AT + 3] = '\r'; }
static void e_meta_del(uint8_t *p) { p[SMALL_META_AT + 3] = 0x7F; }
static void e_meta_esc(uint8_t *p) { p[SMALL_META_AT + 3] = 0x1B; }
static void e_meta_lone_cont(uint8_t *p) { p[SMALL_META_AT + 3] = 0x80; }
static void e_meta_c0(uint8_t *p) { p[SMALL_META_AT + 3] = 0xC0; p[SMALL_META_AT + 4] = 0xAF; }
static void e_meta_ff(uint8_t *p) { p[SMALL_META_AT + 3] = 0xFF; }
static void e_meta_overlong3(uint8_t *p)
{
    p[SMALL_META_AT + 3] = 0xE0; p[SMALL_META_AT + 4] = 0x80; p[SMALL_META_AT + 5] = 0xAF;
}
static void e_meta_surrogate(uint8_t *p)
{
    p[SMALL_META_AT + 3] = 0xED; p[SMALL_META_AT + 4] = 0xA0; p[SMALL_META_AT + 5] = 0x80;
}
static void e_meta_above_max(uint8_t *p)
{
    p[SMALL_META_AT + 3] = 0xF4; p[SMALL_META_AT + 4] = 0x90; p[SMALL_META_AT + 5] = 0x80;
    p[SMALL_META_AT + 6] = 0x80;
}
static void e_meta_f5(uint8_t *p) { p[SMALL_META_AT + 3] = 0xF5; }
static void e_meta_cut_at_end(uint8_t *p) { p[SMALL_META_AT + SMALL_META_LEN - 1u] = 0xE0; }
static void e_meta_pad_1(uint8_t *p) { p[SMALL_META_AT + SMALL_META_LEN] = 1; }
static void e_meta_pad_last(uint8_t *p) { p[SMALL_DATA_AT - 1u] = '\n'; }

/* Changes that leave a valid pack. */
static void ok_meta_utf8(uint8_t *p)
{
    /* U+0939 (a Devanagari letter), U+00E9, U+1F600: 3 + 2 + 4 bytes */
    static const uint8_t s[] = { 0xE0, 0xA4, 0xB9, 0xC3, 0xA9, 0xF0, 0x9F, 0x98, 0x80 };
    memcpy(p + SMALL_META_AT + 6, s, sizeof s);
}
static void ok_pack_version(uint8_t *p) { vtp_put32(p + 20, 0xFFFFFFFFu); }
static void ok_flags_clear(uint8_t *p) { vtp_put16(p + 18, 0); }
static void ok_pcm(uint8_t *p) { p[SMALL_DATA_AT + 5] ^= 0xFFu; }
static void ok_last_id(uint8_t *p) { vtp_put32(p + IDX(3), 65535); }

SB_TEST(every_rule_is_enforced)
{
    static const struct {
        edit_fn edit;
        sb_voicepack_status_t want;
        const char *name;
    } cases[] = {
#define C(fn, st) { fn, st, #fn }
        C(e_magic, SB_VOICEPACK_ERR_MAGIC),
        C(e_magic_case, SB_VOICEPACK_ERR_MAGIC),
        C(e_version_0, SB_VOICEPACK_ERR_VERSION),
        C(e_version_2, SB_VOICEPACK_ERR_VERSION),
        C(e_version_hi, SB_VOICEPACK_ERR_VERSION),
        C(e_header_size_small, SB_VOICEPACK_ERR_HEADER),
        C(e_header_size_big, SB_VOICEPACK_ERR_HEADER),
        C(e_reserved_first, SB_VOICEPACK_ERR_HEADER),
        C(e_reserved_last, SB_VOICEPACK_ERR_HEADER),
        C(e_rate_8k, SB_VOICEPACK_ERR_AUDIO),
        C(e_rate_44k, SB_VOICEPACK_ERR_AUDIO),
        C(e_bits_8, SB_VOICEPACK_ERR_AUDIO),
        C(e_bits_24, SB_VOICEPACK_ERR_AUDIO),
        C(e_channels_2, SB_VOICEPACK_ERR_AUDIO),
        C(e_channels_0, SB_VOICEPACK_ERR_AUDIO),
        C(e_flag_unknown, SB_VOICEPACK_ERR_HEADER),
        C(e_flag_high, SB_VOICEPACK_ERR_HEADER),
        C(e_count_0, SB_VOICEPACK_ERR_HEADER),
        C(e_count_over, SB_VOICEPACK_ERR_HEADER),
        C(e_count_huge, SB_VOICEPACK_ERR_HEADER),
        C(e_count_less, SB_VOICEPACK_ERR_SIZE),
        C(e_count_more, SB_VOICEPACK_ERR_SIZE),
        C(e_meta_over, SB_VOICEPACK_ERR_HEADER),
        C(e_meta_huge, SB_VOICEPACK_ERR_HEADER),
        C(e_meta_shorter, SB_VOICEPACK_ERR_SIZE),
        C(e_meta_longer, SB_VOICEPACK_ERR_SIZE),
        C(e_data_0, SB_VOICEPACK_ERR_HEADER),
        C(e_data_odd, SB_VOICEPACK_ERR_HEADER),
        C(e_data_less, SB_VOICEPACK_ERR_SIZE),
        C(e_data_more, SB_VOICEPACK_ERR_SIZE),
        C(e_data_huge, SB_VOICEPACK_ERR_SIZE),
        C(e_total_less, SB_VOICEPACK_ERR_SIZE),
        C(e_total_more, SB_VOICEPACK_ERR_SIZE),
        C(e_total_0, SB_VOICEPACK_ERR_SIZE),
        C(e_total_huge, SB_VOICEPACK_ERR_SIZE),
        C(e_id_0, SB_VOICEPACK_ERR_INDEX),
        C(e_id_over, SB_VOICEPACK_ERR_INDEX),
        C(e_id_huge, SB_VOICEPACK_ERR_INDEX),
        C(e_id_dup, SB_VOICEPACK_ERR_INDEX),
        C(e_id_descending, SB_VOICEPACK_ERR_INDEX),
        C(e_len_0, SB_VOICEPACK_ERR_INDEX),
        C(e_len_odd, SB_VOICEPACK_ERR_INDEX),
        C(e_len_short, SB_VOICEPACK_ERR_INDEX),
        C(e_len_long, SB_VOICEPACK_ERR_INDEX),
        C(e_len_huge, SB_VOICEPACK_ERR_INDEX),
        C(e_len_wraps, SB_VOICEPACK_ERR_INDEX),
        C(e_len_wraps_back_into_step, SB_VOICEPACK_ERR_INDEX),
        C(e_two_odd_lengths, SB_VOICEPACK_ERR_INDEX),
        C(e_last_short, SB_VOICEPACK_ERR_INDEX),
        C(e_last_long, SB_VOICEPACK_ERR_INDEX),
        C(e_off_first, SB_VOICEPACK_ERR_INDEX),
        C(e_off_gap, SB_VOICEPACK_ERR_INDEX),
        C(e_off_overlap, SB_VOICEPACK_ERR_INDEX),
        C(e_off_same, SB_VOICEPACK_ERR_INDEX),
        C(e_off_odd, SB_VOICEPACK_ERR_INDEX),
        C(e_off_huge, SB_VOICEPACK_ERR_INDEX),
        C(e_off_past, SB_VOICEPACK_ERR_INDEX),
        C(e_off_into_hash, SB_VOICEPACK_ERR_INDEX),
        C(e_off_wraps_to_start, SB_VOICEPACK_ERR_INDEX),
        C(e_meta_nul, SB_VOICEPACK_ERR_META),
        C(e_meta_tab, SB_VOICEPACK_ERR_META),
        C(e_meta_cr, SB_VOICEPACK_ERR_META),
        C(e_meta_del, SB_VOICEPACK_ERR_META),
        C(e_meta_esc, SB_VOICEPACK_ERR_META),
        C(e_meta_lone_cont, SB_VOICEPACK_ERR_META),
        C(e_meta_c0, SB_VOICEPACK_ERR_META),
        C(e_meta_ff, SB_VOICEPACK_ERR_META),
        C(e_meta_overlong3, SB_VOICEPACK_ERR_META),
        C(e_meta_surrogate, SB_VOICEPACK_ERR_META),
        C(e_meta_above_max, SB_VOICEPACK_ERR_META),
        C(e_meta_f5, SB_VOICEPACK_ERR_META),
        C(e_meta_cut_at_end, SB_VOICEPACK_ERR_META),
        C(e_meta_pad_1, SB_VOICEPACK_ERR_META),
        C(e_meta_pad_last, SB_VOICEPACK_ERR_META),
        C(ok_meta_utf8, SB_VOICEPACK_OK),
        C(ok_pack_version, SB_VOICEPACK_OK),
        C(ok_flags_clear, SB_VOICEPACK_OK),
        C(ok_pcm, SB_VOICEPACK_OK),
        C(ok_last_id, SB_VOICEPACK_OK),
#undef C
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        sb_voicepack_status_t got = open_edited(cases[i].edit);
        if (got != cases[i].want) {
            printf("case %s: got %s, want %s\n", cases[i].name, vtp_status_name(got),
                   vtp_status_name(cases[i].want));
        }
        SB_CHECK_EQ_I(got, cases[i].want);
    }
}

SB_TEST(a_wrong_hash_is_refused)
{
    uint8_t copy[sizeof small_pack];
    size_t i;

    /* Each of the 32 hash bytes matters. */
    for (i = 0; i < SB_VOICEPACK_HASH_SIZE; i++) {
        memcpy(copy, small_pack, small_total);
        copy[small_total - SB_VOICEPACK_HASH_SIZE + i] ^= 0x01u;
        SB_CHECK_EQ_I(open_exact(copy, small_total, small_total), SB_VOICEPACK_ERR_HASH);
    }
    /* One PCM bit changed, hash left alone. */
    memcpy(copy, small_pack, small_total);
    copy[SMALL_DATA_AT + 20] ^= 0x10u;
    SB_CHECK_EQ_I(open_exact(copy, small_total, small_total), SB_VOICEPACK_ERR_HASH);
    /* A hash of the right bytes but the wrong range (data only) is no good. */
    memcpy(copy, small_pack, small_total);
    test_sha256(copy + SMALL_DATA_AT, 58, copy + small_total - 32);
    SB_CHECK_EQ_I(open_exact(copy, small_total, small_total), SB_VOICEPACK_ERR_HASH);
}

SB_TEST(a_failing_sha256_refuses_the_pack)
{
    sb_voicepack_t pack;

    SB_CHECK_EQ_I(sb_voicepack_open(&pack, small_pack, small_total, vtp_sha_broken, NULL),
                  SB_VOICEPACK_ERR_HASH);
    SB_CHECK(pack.base == NULL);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, small_pack, small_total, vtp_sha_dead, NULL),
                  SB_VOICEPACK_ERR_HASH);
    SB_CHECK(pack.base == NULL);
    SB_CHECK(!sb_voicepack_find(&pack, SB_CLIP_EN_1, NULL, NULL));
}

/* The hash covers header, index, metadata, padding and data: all of it. */
static bool sha_recording(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    const void **seen = (const void **)ctx;

    seen[0] = data;
    seen[1] = (const void *)(data + len);
    test_sha256(data, len, out);
    return true;
}

SB_TEST(the_hash_covers_everything_before_it)
{
    sb_voicepack_t pack;
    const void *seen[2] = { NULL, NULL };

    SB_REQUIRE(sb_voicepack_open(&pack, small_pack, small_total, sha_recording, (void *)seen) ==
               SB_VOICEPACK_OK);
    SB_CHECK(seen[0] == (const void *)small_pack);
    SB_CHECK(seen[1] == (const void *)(small_pack + small_total - SB_VOICEPACK_HASH_SIZE));
}

/*
 * Change any single bit anywhere in the pack and leave the hash alone: the
 * pack must be refused. No altered content is ever accepted silently.
 */
SB_TEST(every_single_bit_flip_is_refused)
{
    uint8_t copy[sizeof small_pack];
    size_t byte;
    unsigned bit;
    unsigned long refused = 0;

    for (byte = 0; byte < small_total; byte++) {
        for (bit = 0; bit < 8; bit++) {
            memcpy(copy, small_pack, small_total);
            copy[byte] ^= (uint8_t)(1u << bit);
            if (open_exact(copy, small_total, small_total) == SB_VOICEPACK_OK) {
                printf("bit %u of byte %zu flipped and the pack still opened\n", bit, byte);
                SB_FAIL("an altered pack was accepted");
                return;
            }
            refused++;
        }
    }
    SB_CHECK_EQ_U(refused, small_total * 8u);
}

/* The same with whole bytes replaced by 0x00, 0xFF and their complement. */
SB_TEST(every_single_byte_change_is_refused)
{
    uint8_t copy[sizeof small_pack];
    size_t byte;
    unsigned v;
    static const uint8_t values[3] = { 0x00, 0xFF, 0x80 };

    for (byte = 0; byte < small_total; byte++) {
        for (v = 0; v < 4; v++) {
            uint8_t nv = v < 3 ? values[v] : (uint8_t)~small_pack[byte];
            if (nv == small_pack[byte]) {
                continue;
            }
            memcpy(copy, small_pack, small_total);
            copy[byte] = nv;
            if (open_exact(copy, small_total, small_total) == SB_VOICEPACK_OK) {
                printf("byte %zu set to 0x%02x and the pack still opened\n", byte, nv);
                SB_FAIL("an altered pack was accepted");
                return;
            }
        }
    }
    SB_CHECK(1);
}

/*
 * Change any single byte AND put the hash right again (a buggy pack tool,
 * or someone editing a pack by hand). The reader may accept or refuse, but
 * if it accepts, everything it hands out must lie inside the pack and obey
 * the rules; and a change to a byte that has only one legal value must be
 * refused.
 */
SB_TEST(every_byte_change_with_a_fresh_hash_is_refused_or_harmless)
{
    uint8_t copy[sizeof small_pack];
    size_t byte;
    unsigned v;
    unsigned long accepted = 0, refused = 0;

    for (byte = 0; byte < small_total - SB_VOICEPACK_HASH_SIZE; byte++) {
        for (v = 1; v < 256; v += 1) {
            sb_voicepack_t pack;
            sb_voicepack_status_t st;
            uint8_t *heap;
            bool free_byte;

            memcpy(copy, small_pack, small_total);
            copy[byte] ^= (uint8_t)v;
            vtp_rehash(copy, small_total);
            heap = malloc(small_total);
            SB_REQUIRE(heap != NULL);
            memcpy(heap, copy, small_total);
            st = sb_voicepack_open(&pack, heap, small_total, vtp_sha, NULL);
            /* Bytes whose value the format does not pin down: the pack
             * version, the placeholder bit, metadata text, PCM samples, and
             * clip IDs (within their ordering). Everything else is fixed. */
            free_byte = (byte >= 20 && byte < 24) || byte == 18 ||
                        (byte >= SMALL_META_AT && byte < SMALL_META_AT + SMALL_META_LEN) ||
                        (byte >= SMALL_DATA_AT) ||
                        (byte >= IDX(0) && byte < IDX(SMALL_CLIPS) && (byte - IDX(0)) % 12u < 4u);
            if (st == SB_VOICEPACK_OK) {
                accepted++;
                if (!free_byte) {
                    printf("byte %zu ^ 0x%02x with a fresh hash was accepted\n", byte, v);
                    SB_FAIL("a change to a fixed byte was accepted");
                    free(heap);
                    return;
                }
                (void)walk(&pack, heap, small_total);
            } else {
                refused++;
                SB_CHECK(pack.base == NULL);
            }
            free(heap);
        }
    }
    SB_CHECK(accepted > 0);
    SB_CHECK(refused > accepted);
}

/* A pack cut short at every possible length is refused, without reading
 * past the bytes that are there. */
SB_TEST(truncated_at_every_length)
{
    size_t len;

    for (len = 0; len < small_total; len++) {
        sb_voicepack_status_t st = open_exact(small_pack, len, len);
        if (len < SB_VOICEPACK_MIN_SIZE) {
            SB_CHECK_EQ_I(st, SB_VOICEPACK_ERR_TOO_SHORT);
        } else {
            SB_CHECK_EQ_I(st, SB_VOICEPACK_ERR_SIZE);
        }
    }
    SB_CHECK_EQ_I(open_exact(small_pack, small_total, small_total), SB_VOICEPACK_OK);
}

/*
 * Sizes that only add up when the sum wraps round 32 bits must be refused.
 * The reader is told the buffer is as large as memory itself (a lie), so a
 * wrapped sum would send it far outside the block and stop the test.
 */
SB_TEST(sizes_that_wrap_32_bits_are_refused)
{
    static const struct {
        uint32_t count, meta, data;
    } cases[] = {
        { 1, 0, 0xFFFFFFFEu },        /* wraps */
        { 4096, 4096, 0xFFFFFFFEu },  /* wraps */
        { 4, 37, 0xFFFFFFFEu - 150u }, /* wraps to 32 */
        { 2, 3, 0xFFFFFFF8u },        /* wraps */
        { 4096, 0, 0xFFFFFFF0u },     /* wraps */
        { 1, 4096, 0xFFFFF000u },     /* wraps */
        { 4, 37, 0xFFFFFF00u },       /* does not wrap, but is far too big */
        { 4, 37, 0x80000000u },       /* does not wrap, but is far too big */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint8_t *heap = malloc(small_total);
        sb_voicepack_t pack;
        uint64_t real;
        sb_voicepack_status_t st;

        SB_REQUIRE(heap != NULL);
        memcpy(heap, small_pack, small_total);
        vtp_put32(heap + 24, cases[i].count);
        vtp_put32(heap + 28, cases[i].meta);
        vtp_put32(heap + 32, cases[i].data);
        real = 64u + 12u * (uint64_t)cases[i].count + (((uint64_t)cases[i].meta + 3u) & ~3ull) +
               cases[i].data + 32u;
        vtp_put32(heap + 8, (uint32_t)real); /* the sum, wrapped to 32 bits */
        st = sb_voicepack_open(&pack, heap, SIZE_MAX, vtp_sha, NULL);
        if (real > 0xFFFFFFFFu) {
            SB_CHECK_EQ_I(st, SB_VOICEPACK_ERR_SIZE);
        } else {
            SB_CHECK(st != SB_VOICEPACK_OK);
        }
        SB_CHECK(pack.base == NULL);
        free(heap);
    }
}

/*
 * The sharpest form of the same attack: sizes whose 32-bit sum wraps round
 * to EXACTLY the true size of the buffer. A reader that added in 32 bits
 * would take 4096 index entries from a 242-byte pack.
 */
SB_TEST(a_wrapped_sum_equal_to_the_real_size_is_refused)
{
    uint8_t copy[sizeof small_pack];
    /* 64 + 12 * 4096 + 40 + d + 32 = 2^32 + small_total */
    uint32_t d = (uint32_t)(0x100000000ull + small_total - (64u + 12u * 4096u + 40u + 32u));

    memcpy(copy, small_pack, small_total);
    vtp_put32(copy + 24, 4096);
    vtp_put32(copy + 32, d);
    SB_CHECK_EQ_U(d % 2u, 0);
    SB_CHECK_EQ_U((uint32_t)(64u + 12u * 4096u + 40u + d + 32u), small_total);
    SB_CHECK_EQ_U(vtp_get32(copy + 8), small_total); /* the total field already "matches" */
    vtp_rehash(copy, small_total);
    SB_CHECK_EQ_I(open_exact(copy, small_total, small_total), SB_VOICEPACK_ERR_SIZE);
}

/* ---- limits --------------------------------------------------------- */

SB_TEST(clip_count_limit)
{
    static uint8_t buf[64 + 12 * (SB_VOICEPACK_MAX_CLIPS + 1) + 2 * (SB_VOICEPACK_MAX_CLIPS + 1) +
                       32];
    static vtp_clip_t clips[SB_VOICEPACK_MAX_CLIPS + 1];
    static const uint8_t pcm[2] = { 0x34, 0x12 };
    sb_voicepack_t pack;
    size_t total;
    uint32_t i;

    for (i = 0; i <= SB_VOICEPACK_MAX_CLIPS; i++) {
        clips[i].id = 100u + i * 3u;
        clips[i].pcm = pcm;
        clips[i].len = 2;
    }
    total = vtp_build(buf, sizeof buf, clips, SB_VOICEPACK_MAX_CLIPS, NULL, 0, 0);
    SB_REQUIRE(total > 0);
    SB_REQUIRE(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(pack.clip_count, SB_VOICEPACK_MAX_CLIPS);
    (void)walk(&pack, buf, total);
    for (i = 0; i < SB_VOICEPACK_MAX_CLIPS; i++) {
        SB_CHECK(sb_voicepack_find(&pack, (sb_clip_id_t)(100u + i * 3u), NULL, NULL));
        SB_CHECK(!sb_voicepack_find(&pack, (sb_clip_id_t)(101u + i * 3u), NULL, NULL));
    }
    SB_CHECK(!sb_voicepack_find(&pack, 99, NULL, NULL));

    total = vtp_build(buf, sizeof buf, clips, SB_VOICEPACK_MAX_CLIPS + 1u, NULL, 0, 0);
    SB_REQUIRE(total > 0);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL), SB_VOICEPACK_ERR_HEADER);
}

SB_TEST(metadata_length_limit)
{
    static uint8_t buf[64 + 12 + SB_VOICEPACK_MAX_META + 8 + 2 + 32];
    static char meta[SB_VOICEPACK_MAX_META + 2];
    static const uint8_t pcm[2] = { 1, 1 };
    vtp_clip_t clip = { SB_CLIP_EN_1, pcm, 2 };
    sb_voicepack_t pack;
    size_t total;

    memset(meta, 'a', sizeof meta);
    meta[1] = '=';
    meta[SB_VOICEPACK_MAX_META - 1u] = '\n';
    meta[SB_VOICEPACK_MAX_META] = '\0';
    total = vtp_build(buf, sizeof buf, &clip, 1, meta, 0, 0);
    SB_REQUIRE(total > 0);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL), SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(pack.meta_length, SB_VOICEPACK_MAX_META);
    meta[SB_VOICEPACK_MAX_META - 1u] = 'a';
    meta[SB_VOICEPACK_MAX_META] = '\n';
    meta[SB_VOICEPACK_MAX_META + 1u] = '\0';
    total = vtp_build(buf, sizeof buf, &clip, 1, meta, 0, 0);
    SB_REQUIRE(total > 0);
    SB_CHECK_EQ_I(sb_voicepack_open(&pack, buf, total, vtp_sha, NULL), SB_VOICEPACK_ERR_HEADER);
}

/* ---- which clips a language still needs ----------------------------- */

static uint8_t big_buf[64 + 12 * SB_VOICE_CLIP_COUNT + 16 + 4 * SB_VOICE_CLIP_COUNT + 32];

/* A pack holding the table's clips that `want` selects. */
static size_t build_from_table(bool (*want)(const sb_voice_clip_t *c))
{
    static vtp_clip_t clips[SB_VOICE_CLIP_COUNT];
    static uint8_t pcm[SB_VOICE_CLIP_COUNT][4];
    uint32_t n = 0;
    size_t i;

    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        if (!want(&sb_voice_clips[i])) {
            continue;
        }
        pcm[n][0] = (uint8_t)(sb_voice_clips[i].id & 0xFFu);
        pcm[n][1] = (uint8_t)(sb_voice_clips[i].id >> 8);
        pcm[n][2] = 0x55;
        pcm[n][3] = 0xAA;
        clips[n].id = sb_voice_clips[i].id;
        clips[n].pcm = pcm[n];
        clips[n].len = 4;
        n++;
    }
    return vtp_build(big_buf, sizeof big_buf, clips, n, "label=table\n", 0, 1);
}

static bool want_all(const sb_voice_clip_t *c) { (void)c; return true; }
static bool want_en(const sb_voice_clip_t *c) { return c->lang == SB_LANG_EN; }
static bool want_all_but_three(const sb_voice_clip_t *c)
{
    return c->id != SB_CLIP_HI_25 && c->id != SB_CLIP_HI_SAU && c->id != SB_CLIP_EN_LAKH;
}

SB_TEST(a_full_pack_lacks_nothing)
{
    sb_voicepack_t pack;
    sb_clip_id_t out[4] = { 7, 7, 7, 7 };
    size_t total = build_from_table(want_all);
    size_t i;

    SB_REQUIRE(total > 0);
    SB_REQUIRE(sb_voicepack_open(&pack, big_buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(pack.clip_count, SB_VOICE_CLIP_COUNT);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_EN, out, 4), 0);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, out, 4), 0);
    SB_CHECK_EQ_U(out[0], 7);
    /* Every clip of the table is found, with the bytes that were put in. */
    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        const uint8_t *pcm = NULL;
        uint32_t bytes = 0;
        SB_REQUIRE(sb_voicepack_find(&pack, sb_voice_clips[i].id, &pcm, &bytes));
        SB_CHECK_EQ_U(bytes, 4);
        SB_CHECK_EQ_U((unsigned)pcm[0] | ((unsigned)pcm[1] << 8), sb_voice_clips[i].id);
    }
    (void)walk(&pack, big_buf, total);
}

SB_TEST(missing_clips_are_listed_per_language)
{
    sb_voicepack_t pack;
    sb_clip_id_t out[SB_VOICE_CLIP_COUNT + 1];
    size_t total, i;

    total = build_from_table(want_en);
    SB_REQUIRE(total > 0);
    SB_REQUIRE(sb_voicepack_open(&pack, big_buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_EN, NULL, 0), 0);
    memset(out, 0, sizeof out);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, out, SB_VOICE_CLIP_COUNT),
                  SB_VOICE_CLIP_COUNT_HI);
    for (i = 0; i < SB_VOICE_CLIP_COUNT_HI; i++) {
        const sb_voice_clip_t *c = sb_voice_clip_find(out[i]);
        SB_REQUIRE(c != NULL);
        SB_CHECK_EQ_U(c->lang, SB_LANG_HI);
        if (i > 0) {
            SB_CHECK(out[i] > out[i - 1]); /* in ID order, each once */
        }
    }
    SB_CHECK_EQ_U(out[SB_VOICE_CLIP_COUNT_HI], 0); /* nothing written past the count */

    total = build_from_table(want_all_but_three);
    SB_REQUIRE(total > 0);
    SB_REQUIRE(sb_voicepack_open(&pack, big_buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    memset(out, 0, sizeof out);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_EN, out, 8), 1);
    SB_CHECK_EQ_U(out[0], SB_CLIP_EN_LAKH);
    SB_CHECK_EQ_U(out[1], 0);
    memset(out, 0, sizeof out);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, out, 8), 2);
    SB_CHECK_EQ_U(out[0], SB_CLIP_HI_25);
    SB_CHECK_EQ_U(out[1], SB_CLIP_HI_SAU);
    /* A buffer smaller than the answer: the count is still the full count. */
    memset(out, 0, sizeof out);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, out, 1), 2);
    SB_CHECK_EQ_U(out[0], SB_CLIP_HI_25);
    SB_CHECK_EQ_U(out[1], 0);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, NULL, 0), 2);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, NULL, 5), 2);
    /* An unknown language asks for nothing. */
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_COUNT, out, 8), 0);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, (sb_lang_t)77, out, 8), 0);
}

SB_TEST(a_closed_pack_lacks_everything)
{
    sb_voicepack_t pack;
    sb_clip_id_t one[1];

    memset(&pack, 0, sizeof pack);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_EN, NULL, 0), SB_VOICE_CLIP_COUNT_EN);
    SB_CHECK_EQ_U(sb_voicepack_missing(&pack, SB_LANG_HI, NULL, 0), SB_VOICE_CLIP_COUNT_HI);
    SB_CHECK_EQ_U(sb_voicepack_missing(NULL, SB_LANG_HI, NULL, 0), SB_VOICE_CLIP_COUNT_HI);
    one[0] = SB_CLIP_EN_1;
    SB_CHECK(!sb_voicepack_has_all(&pack, one, 1));
    SB_CHECK(!sb_voicepack_has_all(NULL, one, 1));
    SB_CHECK(sb_voicepack_has_all(NULL, one, 0)); /* an empty list needs nothing */
}

/* Can this pack say this announcement? The check the player makes first. */
SB_TEST(has_all_for_an_announcement)
{
    sb_voicepack_t pack;
    sb_clip_id_t seq[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;
    size_t total = build_from_table(want_all_but_three);

    SB_REQUIRE(total > 0);
    SB_REQUIRE(sb_voicepack_open(&pack, big_buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    /* Rs 125.50 in Hindi needs hi_25 and hi_sau, which this pack lacks. */
    SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 12550, seq,
                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
    SB_CHECK(!sb_voicepack_has_all(&pack, seq, n));
    /* In English it needs neither, nor "lakh". */
    SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, 12550, seq,
                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
    SB_CHECK(sb_voicepack_has_all(&pack, seq, n));
    SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, 10000000, seq,
                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
    SB_CHECK(!sb_voicepack_has_all(&pack, seq, n)); /* one lakh rupees */
    SB_CHECK(sb_voicepack_has_all(&pack, seq, 0));
    SB_CHECK(!sb_voicepack_has_all(&pack, NULL, 3));
    seq[0] = SB_CLIP_NONE;
    SB_CHECK(!sb_voicepack_has_all(&pack, seq, 1));

    /* With the full pack every announcement of every amount can be said. */
    total = build_from_table(want_all);
    SB_REQUIRE(sb_voicepack_open(&pack, big_buf, total, vtp_sha, NULL) == SB_VOICEPACK_OK);
    {
        int kind;
        uint64_t p;
        for (kind = 0; kind < (int)SB_VOICE_KIND_COUNT; kind++) {
            for (p = 1; p <= SB_PAISE_HARD_MAX; p += UINT64_C(1234567891)) {
                SB_REQUIRE(sb_voice_announce((sb_voice_kind_t)kind, SB_LANG_MODE_EN_HI, p, seq,
                                             SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
                SB_CHECK(sb_voicepack_has_all(&pack, seq, n));
            }
        }
    }
}

/* ---- random damage --------------------------------------------------- */

static uint32_t rng_state = 0x2026C0DEu;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

/*
 * Random edits to the header, index and metadata of the small pack, with a
 * fresh hash each time, in an exact-size heap block. Whatever the reader
 * accepts must be safe to walk; the sanitizer watches every read.
 */
SB_TEST(random_damage_with_a_fresh_hash_is_never_unsafe)
{
    const char *env = getenv("SB_FUZZ_ITERS");
    unsigned long iters = env != NULL ? strtoul(env, NULL, 10) : 200000ul;
    unsigned long i, accepted = 0;
    static const uint32_t interesting[] = { 0,          1,          2,          3,
                                            4,          12,         56,         57,
                                            58,         59,         60,         64,
                                            0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu, 0xFFFFFFFFu,
                                            65535,      65536,      4096,       4097 };

    for (i = 0; i < iters; i++) {
        uint8_t *heap = malloc(small_total);
        sb_voicepack_t pack;
        unsigned edits = 1u + rng() % 3u;
        unsigned e;

        SB_REQUIRE(heap != NULL);
        memcpy(heap, small_pack, small_total);
        for (e = 0; e < edits; e++) {
            /* Aim at the structured part: header, index, metadata. */
            size_t at = rng() % SMALL_DATA_AT;
            if (rng() % 2u == 0u && at + 4u <= SMALL_DATA_AT) {
                at &= ~(size_t)3u;
                uint32_t pick = interesting[rng() % (sizeof interesting / sizeof interesting[0])];
                vtp_put32(heap + at, pick + (rng() % 3u) - 1u);
            } else {
                heap[at] = (uint8_t)rng();
            }
        }
        vtp_rehash(heap, small_total);
        if (sb_voicepack_open(&pack, heap, small_total, vtp_sha, NULL) == SB_VOICEPACK_OK) {
            accepted++;
            (void)walk(&pack, heap, small_total);
        } else {
            SB_CHECK(pack.base == NULL);
        }
        free(heap);
    }
    printf("  random damage: %lu packs, %lu still valid and walked safely\n", iters, accepted);
    SB_CHECK(accepted < iters);
}

int main(void)
{
    sb_test_begin("voicepack");
    make_small();
    SB_RUN(layout_constants);
    SB_RUN(a_good_pack_opens_and_every_field_is_right);
    SB_RUN(find_misses_cleanly);
    SB_RUN(a_pack_inside_a_larger_buffer_opens);
    SB_RUN(the_pack_may_start_at_any_address);
    SB_RUN(metadata_lookup);
    SB_RUN(a_pack_without_metadata_and_without_the_placeholder_flag);
    SB_RUN(metadata_of_every_padding_length);
    SB_RUN(metadata_may_not_borrow_bytes_from_the_data);
    SB_RUN(bad_arguments);
    SB_RUN(every_rule_is_enforced);
    SB_RUN(a_wrong_hash_is_refused);
    SB_RUN(a_failing_sha256_refuses_the_pack);
    SB_RUN(the_hash_covers_everything_before_it);
    SB_RUN(every_single_bit_flip_is_refused);
    SB_RUN(every_single_byte_change_is_refused);
    SB_RUN(every_byte_change_with_a_fresh_hash_is_refused_or_harmless);
    SB_RUN(truncated_at_every_length);
    SB_RUN(sizes_that_wrap_32_bits_are_refused);
    SB_RUN(a_wrapped_sum_equal_to_the_real_size_is_refused);
    SB_RUN(clip_count_limit);
    SB_RUN(metadata_length_limit);
    SB_RUN(a_full_pack_lacks_nothing);
    SB_RUN(missing_clips_are_listed_per_language);
    SB_RUN(a_closed_pack_lacks_everything);
    SB_RUN(has_all_for_an_announcement);
    SB_RUN(random_damage_with_a_fresh_hash_is_never_unsafe);
    return sb_test_end();
}
