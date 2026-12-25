/*
 * test_voice.c - amounts and announcements as clip lists, and the clip table.
 *
 * The heart of this file is an INVERSE written here, independently of
 * sb_voice.c: it reads a clip list back as a strict grammar and returns the
 * amount. Every whole-rupee amount from Rs 1 to Rs 1,00,000, every paise
 * amount up to Rs 20,000.00, and a sparse sweep up to the hard maximum must
 * decode back to the number that was asked for, in both languages.
 */
#include "sb_test.h"
#include "sb_voice.h"

#include <stdlib.h>

/* ---- helpers -------------------------------------------------------- */

/* A clip list as its stems joined by spaces: "en_1 en_rupee". */
static const char *stems(const sb_clip_id_t *ids, size_t n)
{
    static char buf[1024];
    size_t o = 0;
    size_t i;

    buf[0] = '\0';
    for (i = 0; i < n; i++) {
        const sb_voice_clip_t *c = sb_voice_clip_find(ids[i]);
        o += (size_t)snprintf(buf + o, sizeof buf - o, "%s%s", i ? " " : "", c ? c->stem : "?");
        if (o >= sizeof buf - 40u) {
            break;
        }
    }
    return buf;
}

/* A clip list as it sounds: the transliterations joined by spaces. */
static const char *spoken(const sb_clip_id_t *ids, size_t n)
{
    static char buf[2048];
    size_t o = 0;
    size_t i;

    buf[0] = '\0';
    for (i = 0; i < n; i++) {
        const sb_voice_clip_t *c = sb_voice_clip_find(ids[i]);
        o += (size_t)snprintf(buf + o, sizeof buf - o, "%s%s", i ? " " : "",
                              c ? c->translit : "?");
        if (o >= sizeof buf - 200u) {
            break;
        }
    }
    return buf;
}

static const char *amount_stems(sb_lang_t lang, sb_paise_t paise)
{
    sb_clip_id_t ids[SB_VOICE_AMOUNT_MAX_CLIPS];
    size_t n = 0;

    if (sb_voice_amount(lang, paise, ids, SB_VOICE_AMOUNT_MAX_CLIPS, &n) != SB_VOICE_OK) {
        return "(error)";
    }
    return stems(ids, n);
}

static const char *announce_stems(sb_voice_kind_t kind, sb_lang_mode_t mode, sb_paise_t paise)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;

    if (sb_voice_announce(kind, mode, paise, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) !=
        SB_VOICE_OK) {
        return "(error)";
    }
    return stems(ids, n);
}

/* ---- the inverse: clip list -> amount ------------------------------- */

typedef enum {
    T_NUM, /* a number word; value says which */
    T_HUNDRED,
    T_THOUSAND,
    T_LAKH,
    T_CRORE,
    T_RUPEES,
    T_RUPEE,
    T_PAISE,
    T_PAISA,
    T_AND,
    T_OTHER,
    T_END
} tok_kind_t;

typedef struct {
    tok_kind_t kind;
    unsigned value;
} tok_t;

/* What a clip is, worked out from its stem in the table ("hi_25", "en_lakh"). */
static tok_t classify(sb_lang_t lang, sb_clip_id_t id)
{
    static const struct {
        const char *word;
        tok_kind_t kind;
    } words[SB_LANG_COUNT][9] = {
        { { "hundred", T_HUNDRED }, { "thousand", T_THOUSAND }, { "lakh", T_LAKH },
          { "crore", T_CRORE }, { "rupees", T_RUPEES }, { "rupee", T_RUPEE },
          { "paise", T_PAISE }, { "paisa", T_PAISA }, { "and", T_AND } },
        { { "sau", T_HUNDRED }, { "hazaar", T_THOUSAND }, { "laakh", T_LAKH },
          { "karod", T_CRORE }, { "rupaye", T_RUPEES }, { "rupaya", T_RUPEE },
          { "paise", T_PAISE }, { "paisa", T_PAISA }, { "", T_OTHER } }
    };
    const sb_voice_clip_t *c = sb_voice_clip_find(id);
    tok_t t = { T_OTHER, 0 };
    const char *rest;
    char *endp;
    unsigned long v;
    size_t i;

    if (c == NULL || c->lang != (uint8_t)lang ||
        strncmp(c->stem, lang == SB_LANG_EN ? "en_" : "hi_", 3) != 0) {
        return t;
    }
    rest = c->stem + 3;
    v = strtoul(rest, &endp, 10);
    if (endp != rest && *endp == '\0') {
        t.kind = T_NUM;
        t.value = (unsigned)v;
        return t;
    }
    for (i = 0; i < 9; i++) {
        if (words[lang][i].word[0] != '\0' && strcmp(rest, words[lang][i].word) == 0) {
            t.kind = words[lang][i].kind;
        }
    }
    return t;
}

typedef struct {
    sb_lang_t lang;
    const sb_clip_id_t *ids;
    size_t n;
    size_t pos;
} parser_t;

static tok_t peek(const parser_t *p)
{
    tok_t end = { T_END, 0 };

    return p->pos < p->n ? classify(p->lang, p->ids[p->pos]) : end;
}

/* A number 1..99. English: 1..20 or a ten, then perhaps a unit 1..9. */
static bool parse_two_digits(parser_t *p, unsigned *out)
{
    tok_t t = peek(p);

    if (t.kind != T_NUM || t.value < 1 || t.value > 99) {
        return false;
    }
    p->pos++;
    if (p->lang == SB_LANG_HI) {
        *out = t.value;
        return true;
    }
    if (t.value <= 19) {
        *out = t.value;
        return true;
    }
    if (t.value % 10 != 0) {
        return false; /* English has no single clip for 21..99 off the tens */
    }
    *out = t.value;
    t = peek(p);
    if (t.kind == T_NUM && t.value >= 1 && t.value <= 9) {
        p->pos++;
        *out += t.value;
    }
    return true;
}

/*
 * A whole number: [X crore] [X lakh] [X thousand] [D hundred] [X], in that
 * order, at least one part. X is 1..99, D is 1..9. *plain is set when the
 * number was a bare X with no scale word (only that form may count paise).
 */
static bool parse_number(parser_t *p, uint64_t *out, bool *plain)
{
    static const tok_kind_t scale_kind[4] = { T_CRORE, T_LAKH, T_THOUSAND, T_HUNDRED };
    static const uint64_t scale_value[4] = { 10000000u, 100000u, 1000u, 100u };
    uint64_t total = 0;
    size_t next_scale = 0; /* scales must come in descending order */
    bool any = false;

    *plain = false;
    for (;;) {
        unsigned x;
        tok_t t;
        size_t s;

        if (!parse_two_digits(p, &x)) {
            return false;
        }
        t = peek(p);
        for (s = next_scale; s < 4; s++) {
            if (t.kind == scale_kind[s]) {
                break;
            }
        }
        if (s == 4) {
            /* No scale word (or one out of order): x is the last part. */
            if (t.kind == T_HUNDRED || t.kind == T_THOUSAND || t.kind == T_LAKH ||
                t.kind == T_CRORE) {
                return false; /* a scale repeated or out of order */
            }
            total += x;
            *plain = !any;
            *out = total;
            return true;
        }
        if (scale_kind[s] == T_HUNDRED && x > 9) {
            return false; /* "twenty five hundred" is not Indian numbering */
        }
        p->pos++;
        total += (uint64_t)x * scale_value[s];
        next_scale = s + 1;
        any = true;
        if (peek(p).kind != T_NUM) {
            *out = total;
            return true;
        }
    }
}

/* The whole list must be exactly one amount. */
static bool decode_amount(sb_lang_t lang, const sb_clip_id_t *ids, size_t n, uint64_t *paise)
{
    parser_t p = { lang, ids, n, 0 };
    uint64_t number = 0;
    uint64_t rupees = 0;
    unsigned ps = 0;
    bool plain = false;
    tok_t t;

    if (!parse_number(&p, &number, &plain)) {
        return false;
    }
    t = peek(&p);
    if (t.kind == T_PAISE || t.kind == T_PAISA) {
        /* Paise alone. */
        if (!plain || number > 99 || (t.kind == T_PAISA) != (number == 1)) {
            return false;
        }
        p.pos++;
        *paise = number;
        return p.pos == n;
    }
    if ((t.kind != T_RUPEES && t.kind != T_RUPEE) || (t.kind == T_RUPEE) != (number == 1)) {
        return false;
    }
    p.pos++;
    rupees = number;
    if (p.pos == n) {
        *paise = rupees * 100u;
        return true;
    }
    if (lang == SB_LANG_EN) {
        if (peek(&p).kind != T_AND) {
            return false;
        }
        p.pos++;
    }
    if (!parse_two_digits(&p, &ps)) {
        return false;
    }
    t = peek(&p);
    if ((t.kind != T_PAISE && t.kind != T_PAISA) || (t.kind == T_PAISA) != (ps == 1)) {
        return false;
    }
    p.pos++;
    *paise = rupees * 100u + ps;
    return p.pos == n;
}

/* Which table rows were ever produced, to find clips nothing uses. */
static bool used[SB_VOICE_CLIP_COUNT];
static size_t max_len[SB_LANG_COUNT];

static void note_used(const sb_clip_id_t *ids, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        const sb_voice_clip_t *c = sb_voice_clip_find(ids[i]);
        if (c != NULL) {
            used[c - sb_voice_clips] = true;
        }
    }
}

/* One amount, one language: build, decode, compare. Returns false on a miss. */
static bool round_trip(sb_lang_t lang, uint64_t paise)
{
    sb_clip_id_t ids[SB_VOICE_AMOUNT_MAX_CLIPS + 1];
    size_t n = 0;
    uint64_t back = 0;
    sb_voice_status_t st;

    ids[SB_VOICE_AMOUNT_MAX_CLIPS] = 0xBEEF; /* canary */
    st = sb_voice_amount(lang, paise, ids, SB_VOICE_AMOUNT_MAX_CLIPS, &n);
    if (st != SB_VOICE_OK || n == 0 || n > SB_VOICE_AMOUNT_MAX_CLIPS || ids[n - 1] == 0 ||
        ids[SB_VOICE_AMOUNT_MAX_CLIPS] != 0xBEEF || !decode_amount(lang, ids, n, &back) ||
        back != paise) {
        printf("round trip failed: lang %d paise %llu status %d n %zu back %llu: %s\n",
               (int)lang, (unsigned long long)paise, (int)st, n, (unsigned long long)back,
               stems(ids, n < SB_VOICE_AMOUNT_MAX_CLIPS ? n : SB_VOICE_AMOUNT_MAX_CLIPS));
        return false;
    }
    if (n > max_len[lang]) {
        max_len[lang] = n;
    }
    note_used(ids, n);
    return true;
}

/* ---- the clip table ------------------------------------------------- */

SB_TEST(table_is_sorted_unique_and_complete)
{
    size_t i, j;
    size_t en = 0, hi = 0;

    SB_CHECK_EQ_U(sizeof sb_voice_clips / sizeof sb_voice_clips[0], SB_VOICE_CLIP_COUNT);
    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        const sb_voice_clip_t *c = &sb_voice_clips[i];

        SB_CHECK(c->id != SB_CLIP_NONE);
        if (i > 0) {
            SB_CHECK(c->id > sb_voice_clips[i - 1].id); /* sorted, so IDs are unique */
        }
        SB_REQUIRE(c->stem != NULL && c->text != NULL && c->translit != NULL);
        SB_CHECK(c->stem[0] != '\0');
        SB_CHECK(c->text[0] != '\0');
        SB_CHECK(c->translit[0] != '\0');
        for (j = 0; j < i; j++) {
            if (strcmp(sb_voice_clips[j].stem, c->stem) == 0) {
                SB_FAIL("two clips share a stem");
            }
        }
        if (c->lang == SB_LANG_EN) {
            en++;
            SB_CHECK(c->id >= SB_CLIP_EN_BASE && c->id <= SB_CLIP_EN_LAST);
            SB_CHECK(strncmp(c->stem, "en_", 3) == 0);
        } else if (c->lang == SB_LANG_HI) {
            hi++;
            SB_CHECK(c->id >= SB_CLIP_HI_BASE && c->id <= SB_CLIP_HI_LAST);
            SB_CHECK(strncmp(c->stem, "hi_", 3) == 0);
        } else {
            SB_FAIL("clip with an unknown language");
        }
    }
    SB_CHECK_EQ_U(en, SB_VOICE_CLIP_COUNT_EN);
    SB_CHECK_EQ_U(hi, SB_VOICE_CLIP_COUNT_HI);
    SB_CHECK_EQ_U(en + hi, SB_VOICE_CLIP_COUNT);
}

SB_TEST(table_text_is_in_the_right_script)
{
    size_t i;

    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        const sb_voice_clip_t *c = &sb_voice_clips[i];
        const unsigned char *p;
        bool ascii = true;
        bool devanagari = false;

        for (p = (const unsigned char *)c->translit; *p != '\0'; p++) {
            if (*p >= 0x80 || *p < 0x20) {
                SB_FAIL("transliteration is not plain ASCII");
                break;
            }
        }
        for (p = (const unsigned char *)c->text; *p != '\0'; p++) {
            if (*p >= 0x80) {
                ascii = false;
            }
            /* U+0900..U+097F is E0 A4 80 .. E0 A5 BF in UTF-8. */
            if (p[0] == 0xE0 && (p[1] == 0xA4 || p[1] == 0xA5)) {
                devanagari = true;
            }
        }
        if (c->lang == SB_LANG_EN) {
            SB_CHECK(ascii);
            SB_CHECK_STR(c->text, c->translit); /* English: the text is its own reading */
        } else {
            SB_CHECK(devanagari);
        }
    }
}

SB_TEST(find_hits_every_clip_and_nothing_else)
{
    unsigned id;
    size_t hits = 0;

    for (id = 0; id <= 0xFFFF; id++) {
        const sb_voice_clip_t *c = sb_voice_clip_find((sb_clip_id_t)id);
        if (c != NULL) {
            SB_CHECK_EQ_U(c->id, id);
            hits++;
        }
    }
    SB_CHECK_EQ_U(hits, SB_VOICE_CLIP_COUNT);
    SB_CHECK(sb_voice_clip_find(SB_CLIP_NONE) == NULL);
    SB_CHECK(sb_voice_clip_find(SB_CLIP_EN_BASE) == NULL);      /* 256: no "zero" clip */
    SB_CHECK(sb_voice_clip_find(SB_CLIP_EN_BASE + 21) == NULL); /* 21 is two clips */
    SB_CHECK(sb_voice_clip_find(SB_CLIP_HI_BASE) == NULL);
    SB_CHECK(sb_voice_clip_find(SB_CLIP_HI_BASE + 100) != NULL); /* sau */
    SB_CHECK(sb_voice_clip_find(0xFFFF) == NULL);
}

SB_TEST(number_clips_sit_at_base_plus_n)
{
    char stem[16];
    unsigned n;

    for (n = 1; n <= 99; n++) {
        const sb_voice_clip_t *c = sb_voice_clip_find((sb_clip_id_t)(SB_CLIP_HI_BASE + n));
        SB_REQUIRE(c != NULL);
        snprintf(stem, sizeof stem, "hi_%u", n);
        SB_CHECK_STR(c->stem, stem);
    }
    for (n = 1; n <= 99; n++) {
        const sb_voice_clip_t *c = sb_voice_clip_find((sb_clip_id_t)(SB_CLIP_EN_BASE + n));
        if (n <= 20 || n % 10 == 0) {
            SB_REQUIRE(c != NULL);
            snprintf(stem, sizeof stem, "en_%u", n);
            SB_CHECK_STR(c->stem, stem);
        } else {
            SB_CHECK(c == NULL);
        }
    }
}

/*
 * Spot checks of the Hindi number words against a list typed here by hand
 * (Devanagari as UTF-8 escapes, and the transliteration). The full table
 * was compared with the Central Hindi Directorate's table by script; this
 * guards against a row slipping later. One number from every decade, the
 * irregular "un-" numbers, and the tens.
 */
SB_TEST(hindi_number_words_spot_checks)
{
    static const struct {
        unsigned n;
        const char *text;
        const char *translit;
    } want[] = {
        { 1, "\340\244\217\340\244\225", "ek" },
        { 2, "\340\244\246\340\245\213", "do" },
        { 3, "\340\244\244\340\245\200\340\244\250", "teen" },
        { 4, "\340\244\232\340\244\276\340\244\260", "chaar" },
        { 5, "\340\244\252\340\244\276\340\244\201\340\244\232", "paanch" },
        { 6, "\340\244\233\340\244\271", "chhah" },
        { 7, "\340\244\270\340\244\276\340\244\244", "saat" },
        { 8, "\340\244\206\340\244\240", "aath" },
        { 9, "\340\244\250\340\245\214", "nau" },
        { 10, "\340\244\246\340\244\270", "das" },
        { 11, "\340\244\227\340\245\215\340\244\257\340\244\276\340\244\260\340\244\271", "gyaarah" },
        { 19, "\340\244\211\340\244\250\340\245\215\340\244\250\340\245\200\340\244\270", "unnees" },
        { 20, "\340\244\254\340\245\200\340\244\270", "bees" },
        { 21, "\340\244\207\340\244\225\340\245\215\340\244\225\340\245\200\340\244\270", "ikkees" },
        { 25, "\340\244\252\340\244\232\340\245\215\340\244\232\340\245\200\340\244\270", "pachchees" },
        { 29, "\340\244\211\340\244\250\340\244\244\340\245\200\340\244\270", "untees" },
        { 30, "\340\244\244\340\245\200\340\244\270", "tees" },
        { 39, "\340\244\211\340\244\250\340\244\244\340\244\276\340\244\262\340\245\200\340\244\270", "untaalees" },
        { 40, "\340\244\232\340\244\276\340\244\262\340\245\200\340\244\270", "chaalees" },
        { 49, "\340\244\211\340\244\250\340\244\232\340\244\276\340\244\270", "unchaas" },
        { 50, "\340\244\252\340\244\232\340\244\276\340\244\270", "pachaas" },
        { 59, "\340\244\211\340\244\250\340\244\270\340\244\240", "unsath" },
        { 60, "\340\244\270\340\244\276\340\244\240", "saath" },
        { 69, "\340\244\211\340\244\250\340\244\271\340\244\244\340\245\215\340\244\244\340\244\260", "unhattar" },
        { 70, "\340\244\270\340\244\244\340\245\215\340\244\244\340\244\260", "sattar" },
        { 79, "\340\244\211\340\244\250\340\244\276\340\244\270\340\245\200", "unaasee" },
        { 80, "\340\244\205\340\244\270\340\245\215\340\244\270\340\245\200", "assee" },
        { 89, "\340\244\250\340\244\265\340\244\276\340\244\270\340\245\200", "navaasee" },
        { 90, "\340\244\250\340\244\254\340\245\215\340\244\254\340\245\207", "nabbe" },
        { 99, "\340\244\250\340\244\277\340\244\250\340\245\215\340\244\257\340\244\276\340\244\250\340\244\265\340\245\207", "ninyaanave" },
        { 100, "\340\244\270\340\245\214", "sau" },
    };
    size_t i;

    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        const sb_voice_clip_t *c =
            sb_voice_clip_find((sb_clip_id_t)(SB_CLIP_HI_BASE + want[i].n));
        SB_REQUIRE(c != NULL);
        SB_CHECK_STR(c->text, want[i].text);
        SB_CHECK_STR(c->translit, want[i].translit);
    }
    SB_CHECK_EQ_U(SB_CLIP_HI_SAU, SB_CLIP_HI_BASE + 100);
}

/* Every one of the 99 Hindi number words is different from the others. */
SB_TEST(hindi_number_words_are_all_distinct)
{
    unsigned a, b;

    for (a = 1; a <= 99; a++) {
        for (b = a + 1; b <= 99; b++) {
            const sb_voice_clip_t *ca = sb_voice_clip_find((sb_clip_id_t)(SB_CLIP_HI_BASE + a));
            const sb_voice_clip_t *cb = sb_voice_clip_find((sb_clip_id_t)(SB_CLIP_HI_BASE + b));
            SB_REQUIRE(ca != NULL && cb != NULL);
            if (strcmp(ca->text, cb->text) == 0 || strcmp(ca->translit, cb->translit) == 0) {
                printf("Hindi %u and %u have the same word\n", a, b);
                SB_FAIL("two Hindi numbers share a word");
            }
        }
    }
}

/* ---- fixed amounts, English ----------------------------------------- */

#define RS(r) ((sb_paise_t)(r) * 100u)

SB_TEST(english_whole_rupees)
{
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(1)), "en_1 en_rupee");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(2)), "en_2 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(10)), "en_10 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(19)), "en_19 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(20)), "en_20 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(21)), "en_20 en_1 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(30)), "en_30 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(99)), "en_90 en_9 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(100)), "en_1 en_hundred en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(101)), "en_1 en_hundred en_1 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(110)), "en_1 en_hundred en_10 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(999)), "en_9 en_hundred en_90 en_9 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(1000)), "en_1 en_thousand en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(1001)), "en_1 en_thousand en_1 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(10000)), "en_10 en_thousand en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(99999)),
                 "en_90 en_9 en_thousand en_9 en_hundred en_90 en_9 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(100000)), "en_1 en_lakh en_rupees");
    /* 10 000 000 paise is the protocol's default maximum: one lakh rupees. */
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 10000000), "en_1 en_lakh en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(125000)),
                 "en_1 en_lakh en_20 en_5 en_thousand en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(100001)), "en_1 en_lakh en_1 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(10000000)), "en_1 en_crore en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(12345678)),
                 "en_1 en_crore en_20 en_3 en_lakh en_40 en_5 en_thousand en_6 en_hundred "
                 "en_70 en_8 en_rupees");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, RS(500000000)), "en_50 en_crore en_rupees");
}

SB_TEST(english_with_paise)
{
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 12550),
                 "en_1 en_hundred en_20 en_5 en_rupees en_and en_50 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 125050),
                 "en_1 en_thousand en_2 en_hundred en_50 en_rupees en_and en_50 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 50), "en_50 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 1), "en_1 en_paisa");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 2), "en_2 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 99), "en_90 en_9 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 101), "en_1 en_rupee en_and en_1 en_paisa");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 105), "en_1 en_rupee en_and en_5 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 2001), "en_20 en_rupees en_and en_1 en_paisa");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, 12500050),
                 "en_1 en_lakh en_20 en_5 en_thousand en_rupees en_and en_50 en_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_EN, SB_PAISE_HARD_MAX),
                 "en_90 en_9 en_crore en_90 en_9 en_lakh en_90 en_9 en_thousand en_9 "
                 "en_hundred en_90 en_9 en_rupees en_and en_90 en_9 en_paise");
}

/* ---- fixed amounts, Hindi ------------------------------------------- */

SB_TEST(hindi_whole_rupees)
{
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(1)), "hi_1 hi_rupaya");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(2)), "hi_2 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(19)), "hi_19 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(20)), "hi_20 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(21)), "hi_21 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(99)), "hi_99 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(100)), "hi_1 hi_sau hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(101)), "hi_1 hi_sau hi_1 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(110)), "hi_1 hi_sau hi_10 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(999)), "hi_9 hi_sau hi_99 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(1000)), "hi_1 hi_hazaar hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(1001)), "hi_1 hi_hazaar hi_1 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(10000)), "hi_10 hi_hazaar hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(99999)),
                 "hi_99 hi_hazaar hi_9 hi_sau hi_99 hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(100000)), "hi_1 hi_laakh hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 10000000), "hi_1 hi_laakh hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(125000)), "hi_1 hi_laakh hi_25 hi_hazaar hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(10000000)), "hi_1 hi_karod hi_rupaye");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, RS(12345678)),
                 "hi_1 hi_karod hi_23 hi_laakh hi_45 hi_hazaar hi_6 hi_sau hi_78 hi_rupaye");
}

SB_TEST(hindi_with_paise)
{
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 12550), "hi_1 hi_sau hi_25 hi_rupaye hi_50 hi_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 125050),
                 "hi_1 hi_hazaar hi_2 hi_sau hi_50 hi_rupaye hi_50 hi_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 50), "hi_50 hi_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 1), "hi_1 hi_paisa");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 99), "hi_99 hi_paise");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, 101), "hi_1 hi_rupaya hi_1 hi_paisa");
    SB_CHECK_STR(amount_stems(SB_LANG_HI, SB_PAISE_HARD_MAX),
                 "hi_99 hi_karod hi_99 hi_laakh hi_99 hi_hazaar hi_9 hi_sau hi_99 hi_rupaye "
                 "hi_99 hi_paise");
}

/* The same lists as a person would hear them. */
SB_TEST(amounts_read_naturally)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;

    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_EN, 12550, ids, SB_VOICE_AMOUNT_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_STR(spoken(ids, n), "one hundred twenty five rupees and fifty paise");
    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_HI, 12550, ids, SB_VOICE_AMOUNT_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_STR(spoken(ids, n), "ek sau pachchees rupaye pachaas paise");
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, 12550, ids,
                                    SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_STR(spoken(ids, n),
                 "Payment received. one hundred twenty five rupees and fifty paise "
                 "ek sau pachchees rupaye pachaas paise praapt hue");
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 10000000,
                                    ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_STR(spoken(ids, n), "der se bhugtaan ek laakh rupaye praapt hue");
}

/* ---- the exhaustive round trips ------------------------------------- */

SB_TEST(every_whole_rupee_amount_to_one_lakh_round_trips)
{
    uint64_t r;
    unsigned long done = 0;

    for (r = 1; r <= 100000u; r++) {
        if (!round_trip(SB_LANG_EN, r * 100u) || !round_trip(SB_LANG_HI, r * 100u)) {
            SB_FAIL("round trip failed (details printed above)");
            return;
        }
        done += 2;
    }
    SB_CHECK_EQ_U(done, 200000);
}

SB_TEST(every_paise_amount_to_twenty_thousand_rupees_round_trips)
{
    uint64_t p;
    unsigned long done = 0;

    for (p = 1; p <= 2000000u; p++) {
        if (!round_trip(SB_LANG_EN, p) || !round_trip(SB_LANG_HI, p)) {
            SB_FAIL("round trip failed (details printed above)");
            return;
        }
        done += 2;
    }
    SB_CHECK_EQ_U(done, 4000000);
}

SB_TEST(paise_on_chosen_rupee_amounts_round_trip)
{
    static const uint64_t rupees[] = { 0,      1,       2,        19,        20,       21,
                                       99,     100,     101,      110,       999,      1000,
                                       1001,   10000,   99999,    100000,    100001,   999999,
                                       1000000, 9999999, 10000000, 10000001, 99999999, 100000000,
                                       123456789, 999999999 };
    size_t i;
    unsigned p;

    for (i = 0; i < sizeof rupees / sizeof rupees[0]; i++) {
        for (p = 0; p <= 99; p++) {
            uint64_t paise = rupees[i] * 100u + p;
            if (paise == 0) {
                continue;
            }
            if (!round_trip(SB_LANG_EN, paise) || !round_trip(SB_LANG_HI, paise)) {
                SB_FAIL("round trip failed (details printed above)");
                return;
            }
        }
    }
    SB_CHECK(1);
}

SB_TEST(sparse_sweep_to_the_hard_maximum_round_trips)
{
    uint64_t p;
    unsigned long done = 0;

    /* A prime step, so every digit position takes every value. */
    for (p = 1; p <= SB_PAISE_HARD_MAX; p += 499979u) {
        if (!round_trip(SB_LANG_EN, p) || !round_trip(SB_LANG_HI, p)) {
            SB_FAIL("round trip failed (details printed above)");
            return;
        }
        done++;
    }
    SB_CHECK(round_trip(SB_LANG_EN, SB_PAISE_HARD_MAX));
    SB_CHECK(round_trip(SB_LANG_HI, SB_PAISE_HARD_MAX));
    SB_CHECK(done > 200000u);
}

/* Powers of ten and their neighbours: where grammars usually break. */
SB_TEST(edges_of_every_scale_round_trip)
{
    uint64_t scale;

    for (scale = 1; scale <= 100000000u; scale *= 10u) {
        int d;
        for (d = -2; d <= 2; d++) {
            uint64_t rupees = (uint64_t)((int64_t)scale + d);
            unsigned p;
            if (rupees == 0 || rupees > 999999999u) {
                continue;
            }
            for (p = 0; p <= 99; p += 33) {
                SB_CHECK(round_trip(SB_LANG_EN, rupees * 100u + p));
                SB_CHECK(round_trip(SB_LANG_HI, rupees * 100u + p));
            }
        }
    }
}

/* The inverse must itself be strict, or the round trips prove little. */
SB_TEST(the_inverse_rejects_malformed_lists)
{
    uint64_t v = 0;
    const sb_clip_id_t two_tens[] = { SB_CLIP_EN_20, SB_CLIP_EN_30, SB_CLIP_EN_RUPEES };
    const sb_clip_id_t no_unit[] = { SB_CLIP_EN_5 };
    const sb_clip_id_t wrong_plural[] = { SB_CLIP_EN_1, SB_CLIP_EN_RUPEES };
    const sb_clip_id_t wrong_singular[] = { SB_CLIP_EN_2, SB_CLIP_EN_RUPEE };
    const sb_clip_id_t scale_order[] = { SB_CLIP_EN_1, SB_CLIP_EN_THOUSAND, SB_CLIP_EN_1,
                                         SB_CLIP_EN_LAKH, SB_CLIP_EN_RUPEES };
    const sb_clip_id_t scale_twice[] = { SB_CLIP_EN_1, SB_CLIP_EN_HUNDRED, SB_CLIP_EN_1,
                                         SB_CLIP_EN_HUNDRED, SB_CLIP_EN_RUPEES };
    const sb_clip_id_t big_hundred[] = { SB_CLIP_EN_12, SB_CLIP_EN_HUNDRED, SB_CLIP_EN_RUPEES };
    const sb_clip_id_t no_and[] = { SB_CLIP_EN_1, SB_CLIP_EN_RUPEE, SB_CLIP_EN_5,
                                    SB_CLIP_EN_PAISE };
    const sb_clip_id_t mixed[] = { SB_CLIP_HI_1, SB_CLIP_EN_RUPEE };
    const sb_clip_id_t trailing[] = { SB_CLIP_EN_2, SB_CLIP_EN_RUPEES, SB_CLIP_EN_2 };
    const sb_clip_id_t phrase[] = { SB_CLIP_EN_PAYMENT_RECEIVED };
    const sb_clip_id_t hi_two[] = { SB_CLIP_HI_20, SB_CLIP_HI_1, SB_CLIP_HI_RUPAYE };
    const sb_clip_id_t paise_scaled[] = { SB_CLIP_EN_1, SB_CLIP_EN_HUNDRED, SB_CLIP_EN_PAISE };
    const sb_clip_id_t ok[] = { SB_CLIP_EN_2, SB_CLIP_EN_RUPEES };

#define N(a) (sizeof(a) / sizeof(a)[0])
    SB_CHECK(!decode_amount(SB_LANG_EN, two_tens, N(two_tens), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, no_unit, N(no_unit), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, wrong_plural, N(wrong_plural), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, wrong_singular, N(wrong_singular), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, scale_order, N(scale_order), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, scale_twice, N(scale_twice), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, big_hundred, N(big_hundred), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, no_and, N(no_and), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, mixed, N(mixed), &v));
    SB_CHECK(!decode_amount(SB_LANG_HI, mixed, N(mixed), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, trailing, N(trailing), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, phrase, N(phrase), &v));
    SB_CHECK(!decode_amount(SB_LANG_HI, hi_two, N(hi_two), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, paise_scaled, N(paise_scaled), &v));
    SB_CHECK(!decode_amount(SB_LANG_EN, ok, 0, &v));
    SB_CHECK(decode_amount(SB_LANG_EN, ok, N(ok), &v));
    SB_CHECK_EQ_U(v, 200);
#undef N
}

/* Two different amounts never give the same list (follows from the round
 * trip, checked directly here on neighbours that sound alike). */
SB_TEST(similar_amounts_give_different_lists)
{
    char a[1024];

    snprintf(a, sizeof a, "%s", amount_stems(SB_LANG_EN, RS(1100)));
    SB_CHECK(strcmp(a, amount_stems(SB_LANG_EN, RS(1001))) != 0);
    snprintf(a, sizeof a, "%s", amount_stems(SB_LANG_EN, RS(100)));
    SB_CHECK(strcmp(a, amount_stems(SB_LANG_EN, 100)) != 0); /* Rs 100 vs Rs 1 */
    snprintf(a, sizeof a, "%s", amount_stems(SB_LANG_HI, RS(100000)));
    SB_CHECK(strcmp(a, amount_stems(SB_LANG_HI, RS(1000))) != 0);
    snprintf(a, sizeof a, "%s", amount_stems(SB_LANG_EN, 5000));
    SB_CHECK(strcmp(a, amount_stems(SB_LANG_EN, 50)) != 0); /* Rs 50 vs 50 paise */
}

/* ---- announcements --------------------------------------------------- */

SB_TEST(payment_received_in_each_language_mode)
{
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, 12550),
                 "en_payment_received en_1 en_hundred en_20 en_5 en_rupees en_and en_50 "
                 "en_paise");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 12550),
                 "hi_1 hi_sau hi_25 hi_rupaye hi_50 hi_paise hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, 12550),
                 "en_payment_received en_1 en_hundred en_20 en_5 en_rupees en_and en_50 "
                 "en_paise hi_1 hi_sau hi_25 hi_rupaye hi_50 hi_paise hi_praapt_hue");
}

SB_TEST(late_payment_received)
{
    SB_CHECK_STR(announce_stems(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, RS(500)),
                 "en_late_payment_received en_5 en_hundred en_rupees");
    SB_CHECK_STR(announce_stems(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, RS(500)),
                 "hi_late_payment hi_5 hi_sau hi_rupaye hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, RS(500)),
                 "en_late_payment_received en_5 en_hundred en_rupees "
                 "hi_late_payment hi_5 hi_sau hi_rupaye hi_praapt_hue");
}

/* Hindi: the verb is singular only for exactly one rupee or one paisa. */
SB_TEST(hindi_verb_agrees_with_the_amount)
{
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 100),
                 "hi_1 hi_rupaya hi_praapt_hua");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 1),
                 "hi_1 hi_paisa hi_praapt_hua");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 101),
                 "hi_1 hi_rupaya hi_1 hi_paisa hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 200),
                 "hi_2 hi_rupaye hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 2),
                 "hi_2 hi_paise hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 10000),
                 "hi_1 hi_sau hi_rupaye hi_praapt_hue");
    SB_CHECK_STR(announce_stems(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 100),
                 "hi_late_payment hi_1 hi_rupaya hi_praapt_hua");
}

SB_TEST(payment_phrases_without_an_amount)
{
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, SB_VOICE_NO_AMOUNT),
                 "en_payment_received");
    SB_CHECK_STR(announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, SB_VOICE_NO_AMOUNT),
                 "hi_payment_received");
    SB_CHECK_STR(
        announce_stems(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, SB_VOICE_NO_AMOUNT),
        "en_payment_received hi_payment_received");
    SB_CHECK_STR(
        announce_stems(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, SB_VOICE_NO_AMOUNT),
        "en_late_payment_received hi_late_payment_received");
}

/* Alerts and status phrases are one clip per language and never an amount. */
SB_TEST(other_kinds_never_carry_an_amount)
{
    static const struct {
        sb_voice_kind_t kind;
        const char *en;
        const char *hi;
    } k[] = {
        { SB_VOICE_PAYMENT_FAILED, "en_payment_failed", "hi_payment_failed" },
        { SB_VOICE_AMOUNT_MISMATCH, "en_amount_mismatch", "hi_amount_mismatch" },
        { SB_VOICE_UNMATCHED_PAYMENT, "en_unmatched_payment", "hi_unmatched_payment" },
        { SB_VOICE_USE_ADAPTER, "en_use_adapter", "hi_use_adapter" },
        { SB_VOICE_WIFI_CONNECTED, "en_wifi_connected", "hi_wifi_connected" },
        { SB_VOICE_WIFI_NOT_CONNECTED, "en_wifi_not_connected", "hi_wifi_not_connected" },
    };
    static const sb_paise_t amounts[] = { 0, 1, 12550, SB_PAISE_HARD_MAX,
                                          SB_PAISE_HARD_MAX + 1u, SB_VOICE_NO_AMOUNT };
    size_t i, a;
    char both[128];

    /* and the two alerts and "last payment" */
    SB_CHECK_EQ_U(sizeof k / sizeof k[0] + 3u, SB_VOICE_KIND_COUNT);
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        snprintf(both, sizeof both, "%s %s", k[i].en, k[i].hi);
        for (a = 0; a < sizeof amounts / sizeof amounts[0]; a++) {
            SB_CHECK_STR(announce_stems(k[i].kind, SB_LANG_MODE_EN, amounts[a]), k[i].en);
            SB_CHECK_STR(announce_stems(k[i].kind, SB_LANG_MODE_HI, amounts[a]), k[i].hi);
            SB_CHECK_STR(announce_stems(k[i].kind, SB_LANG_MODE_EN_HI, amounts[a]), both);
        }
    }
}

/* Only the two payment kinds may ever start a list with a "received" clip. */
SB_TEST(alerts_never_sound_like_a_payment)
{
    static const sb_voice_kind_t alerts[] = { SB_VOICE_PAYMENT_FAILED, SB_VOICE_AMOUNT_MISMATCH,
                                              SB_VOICE_UNMATCHED_PAYMENT, SB_VOICE_USE_ADAPTER,
                                              SB_VOICE_WIFI_CONNECTED,
                                              SB_VOICE_WIFI_NOT_CONNECTED };
    static const sb_clip_id_t payment_clips[] = {
        SB_CLIP_EN_PAYMENT_RECEIVED, SB_CLIP_EN_LATE_PAYMENT_RECEIVED,
        SB_CLIP_HI_PAYMENT_RECEIVED, SB_CLIP_HI_LATE_PAYMENT_RECEIVED,
        SB_CLIP_HI_LATE_PAYMENT,     SB_CLIP_HI_PRAAPT_HUE,
        SB_CLIP_HI_PRAAPT_HUA,       SB_CLIP_EN_RUPEES,
        SB_CLIP_EN_RUPEE,            SB_CLIP_HI_RUPAYE,
        SB_CLIP_HI_RUPAYA
    };
    size_t a, i, j;

    for (a = 0; a < sizeof alerts / sizeof alerts[0]; a++) {
        sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
        size_t n = 0;

        SB_CHECK_EQ_I(sb_voice_announce(alerts[a], SB_LANG_MODE_EN_HI, 12550, ids,
                                        SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                      SB_VOICE_OK);
        SB_CHECK_EQ_U(n, 2);
        for (i = 0; i < n; i++) {
            for (j = 0; j < sizeof payment_clips / sizeof payment_clips[0]; j++) {
                SB_CHECK(ids[i] != payment_clips[j]);
            }
        }
    }
}

SB_TEST(announce_lang_matches_announce)
{
    sb_clip_id_t a[SB_VOICE_ANNOUNCE_MAX_CLIPS], b[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    sb_clip_id_t both[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t na = 0, nb = 0, nboth = 0;
    int kind;
    static const sb_paise_t amounts[] = { 1, 100, 12550, 10000000, SB_PAISE_HARD_MAX,
                                          SB_VOICE_NO_AMOUNT };
    size_t i;

    for (kind = 0; kind < (int)SB_VOICE_KIND_COUNT; kind++) {
        for (i = 0; i < sizeof amounts / sizeof amounts[0]; i++) {
            SB_CHECK_EQ_I(sb_voice_announce_lang((sb_voice_kind_t)kind, SB_LANG_EN, amounts[i], a,
                                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &na),
                          SB_VOICE_OK);
            SB_CHECK_EQ_I(sb_voice_announce_lang((sb_voice_kind_t)kind, SB_LANG_HI, amounts[i], b,
                                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &nb),
                          SB_VOICE_OK);
            SB_CHECK_EQ_I(sb_voice_announce((sb_voice_kind_t)kind, SB_LANG_MODE_EN_HI,
                                            amounts[i], both, SB_VOICE_ANNOUNCE_MAX_CLIPS,
                                            &nboth),
                          SB_VOICE_OK);
            SB_CHECK_EQ_U(nboth, na + nb);
            SB_CHECK_MEM(both, a, na * sizeof a[0]);
            SB_CHECK_MEM(both + na, b, nb * sizeof b[0]);
            note_used(both, nboth);
        }
    }
}

/* The amount inside an announcement is the amount that was asked for. */
SB_TEST(announced_amount_decodes_to_the_same_number)
{
    uint64_t p;

    for (p = 1; p <= SB_PAISE_HARD_MAX; p += 7919u * 104729u) {
        sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
        size_t n = 0;
        uint64_t back = 0;

        SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, p, ids,
                                     SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
        SB_REQUIRE(n >= 3 && ids[0] == SB_CLIP_EN_PAYMENT_RECEIVED);
        SB_CHECK(decode_amount(SB_LANG_EN, ids + 1, n - 1, &back));
        SB_CHECK_EQ_U(back, p);

        SB_REQUIRE(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, p, ids,
                                     SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK);
        SB_REQUIRE(n >= 4 && ids[0] == SB_CLIP_HI_LATE_PAYMENT);
        SB_CHECK(ids[n - 1] == SB_CLIP_HI_PRAAPT_HUE || ids[n - 1] == SB_CLIP_HI_PRAAPT_HUA);
        back = 0;
        SB_CHECK(decode_amount(SB_LANG_HI, ids + 1, n - 2, &back));
        SB_CHECK_EQ_U(back, p);
    }
}

/* ---- limits and errors ---------------------------------------------- */

SB_TEST(longest_lists_match_the_documented_maximums)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;

    /* The round-trip tests above have run: they saw the longest amounts. */
    SB_CHECK_EQ_U(max_len[SB_LANG_EN], SB_VOICE_AMOUNT_MAX_CLIPS);
    SB_CHECK_EQ_U(max_len[SB_LANG_EN], 18);
    SB_CHECK_EQ_U(max_len[SB_LANG_HI], 12);

    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN,
                                    SB_PAISE_HARD_MAX, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_EQ_U(n, 19);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI,
                                    SB_PAISE_HARD_MAX, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_EQ_U(n, 14);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI,
                                    SB_PAISE_HARD_MAX, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
    SB_CHECK_EQ_U(n, SB_VOICE_ANNOUNCE_MAX_CLIPS);
    SB_CHECK_EQ_U(n, 33);
}

SB_TEST(amount_out_of_range_is_refused)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 77;
    int lang;

    memset(ids, 0xAB, sizeof ids);
    for (lang = 0; lang < (int)SB_LANG_COUNT; lang++) {
        static const sb_paise_t bad[] = { 0, SB_PAISE_HARD_MAX + 1u, UINT64_C(100000000000),
                                          UINT64_MAX - 1u, UINT64_MAX };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            n = 77;
            SB_CHECK_EQ_I(sb_voice_amount((sb_lang_t)lang, bad[i], ids,
                                          SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                          SB_VOICE_ERR_RANGE);
            SB_CHECK_EQ_U(n, 0);
            SB_CHECK_EQ_U(ids[0], 0xABAB); /* nothing written */
        }
    }
    n = 77;
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI, 0, ids,
                                    SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_ERR_RANGE);
    SB_CHECK_EQ_U(n, 0);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI,
                                    SB_PAISE_HARD_MAX + 1u, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_ERR_RANGE);
    SB_CHECK_EQ_I(sb_voice_announce_lang(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_EN, 0, ids,
                                         SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_ERR_RANGE);
    SB_CHECK_EQ_U(ids[0], 0xABAB);
    /* The largest amount is fine. */
    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_EN, SB_PAISE_HARD_MAX, ids,
                                  SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                  SB_VOICE_OK);
}

SB_TEST(bad_arguments_are_refused)
{
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 77;

    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_EN, 100, NULL, 10, &n), SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_U(n, 0);
    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_EN, 100, ids, 10, NULL), SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_amount(SB_LANG_COUNT, 100, ids, 10, &n), SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_amount((sb_lang_t)99, 100, ids, 10, &n), SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_amount((sb_lang_t)-1, 100, ids, 10, &n), SB_VOICE_ERR_ARG);

    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_KIND_COUNT, SB_LANG_MODE_EN, 100, ids, 33, &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce((sb_voice_kind_t)-1, SB_LANG_MODE_EN, 100, ids, 33, &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce((sb_voice_kind_t)1000, SB_LANG_MODE_EN, 100, ids, 33, &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, (sb_lang_mode_t)3, 100, ids, 33,
                                    &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, (sb_lang_mode_t)-1, 100, ids, 33,
                                    &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, 100, NULL, 33,
                                    &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, 100, ids, 33,
                                    NULL),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce_lang(SB_VOICE_PAYMENT_RECEIVED, (sb_lang_t)2, 100, ids, 33,
                                         &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_I(sb_voice_announce_lang(SB_VOICE_KIND_COUNT, SB_LANG_EN, 100, ids, 33, &n),
                  SB_VOICE_ERR_ARG);
    SB_CHECK_EQ_U(n, 0);
}

/* A buffer one too small writes nothing; exactly big enough works. */
SB_TEST(small_buffers_get_nothing_never_a_partial_list)
{
    static const sb_paise_t amounts[] = { 1, 100, 12550, 12500050, SB_PAISE_HARD_MAX };
    size_t i;
    int lang;

    for (lang = 0; lang < (int)SB_LANG_COUNT; lang++) {
        for (i = 0; i < sizeof amounts / sizeof amounts[0]; i++) {
            sb_clip_id_t full[SB_VOICE_AMOUNT_MAX_CLIPS];
            sb_clip_id_t ids[SB_VOICE_AMOUNT_MAX_CLIPS + 2];
            size_t need = 0;
            size_t cap;

            SB_REQUIRE(sb_voice_amount((sb_lang_t)lang, amounts[i], full,
                                       SB_VOICE_AMOUNT_MAX_CLIPS, &need) == SB_VOICE_OK);
            for (cap = 0; cap <= need; cap++) {
                size_t n = 99;
                size_t j;
                sb_voice_status_t st;

                memset(ids, 0xCD, sizeof ids);
                st = sb_voice_amount((sb_lang_t)lang, amounts[i], ids, cap, &n);
                if (cap < need) {
                    SB_CHECK_EQ_I(st, SB_VOICE_ERR_NO_ROOM);
                    SB_CHECK_EQ_U(n, 0);
                    for (j = 0; j < SB_VOICE_AMOUNT_MAX_CLIPS + 2; j++) {
                        SB_CHECK_EQ_U(ids[j], 0xCDCD);
                    }
                } else {
                    SB_CHECK_EQ_I(st, SB_VOICE_OK);
                    SB_CHECK_EQ_U(n, need);
                    SB_CHECK_MEM(ids, full, need * sizeof full[0]);
                    SB_CHECK_EQ_U(ids[need], 0xCDCD); /* nothing past the list */
                }
            }
        }
    }
    {
        sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS + 1];
        size_t n = 99;

        memset(ids, 0xCD, sizeof ids);
        SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI,
                                        SB_PAISE_HARD_MAX, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS - 1u,
                                        &n),
                      SB_VOICE_ERR_NO_ROOM);
        SB_CHECK_EQ_U(n, 0);
        SB_CHECK_EQ_U(ids[0], 0xCDCD);
        SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_EN_HI,
                                        SB_PAISE_HARD_MAX, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n),
                      SB_VOICE_OK);
        SB_CHECK_EQ_U(ids[SB_VOICE_ANNOUNCE_MAX_CLIPS], 0xCDCD);
        SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_WIFI_CONNECTED, SB_LANG_MODE_EN_HI, 0, ids, 1,
                                        &n),
                      SB_VOICE_ERR_NO_ROOM);
        SB_CHECK_EQ_I(sb_voice_announce(SB_VOICE_WIFI_CONNECTED, SB_LANG_MODE_EN, 0, ids, 0, &n),
                      SB_VOICE_ERR_NO_ROOM);
    }
}

/* Run after everything else: no clip in the table is dead weight. The two "Test"
 * clips stand before a sentence, and sb_sale_announce_clips puts them there
 * (test_sale.c, test_announce.c). */
SB_TEST(every_clip_in_the_table_is_used_by_something)
{
    size_t i;

    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        if (!used[i] && sb_voice_clips[i].id != SB_CLIP_EN_TEST &&
            sb_voice_clips[i].id != SB_CLIP_HI_TEST) {
            printf("clip %u (%s) is never produced\n", (unsigned)sb_voice_clips[i].id,
                   sb_voice_clips[i].stem);
            SB_FAIL("a clip in the table is never used");
        }
    }
    SB_CHECK(1);
}

int main(void)
{
    sb_test_begin("voice");
    SB_RUN(table_is_sorted_unique_and_complete);
    SB_RUN(table_text_is_in_the_right_script);
    SB_RUN(find_hits_every_clip_and_nothing_else);
    SB_RUN(number_clips_sit_at_base_plus_n);
    SB_RUN(hindi_number_words_spot_checks);
    SB_RUN(hindi_number_words_are_all_distinct);
    SB_RUN(english_whole_rupees);
    SB_RUN(english_with_paise);
    SB_RUN(hindi_whole_rupees);
    SB_RUN(hindi_with_paise);
    SB_RUN(amounts_read_naturally);
    SB_RUN(every_whole_rupee_amount_to_one_lakh_round_trips);
    SB_RUN(every_paise_amount_to_twenty_thousand_rupees_round_trips);
    SB_RUN(paise_on_chosen_rupee_amounts_round_trip);
    SB_RUN(sparse_sweep_to_the_hard_maximum_round_trips);
    SB_RUN(edges_of_every_scale_round_trip);
    SB_RUN(the_inverse_rejects_malformed_lists);
    SB_RUN(similar_amounts_give_different_lists);
    SB_RUN(payment_received_in_each_language_mode);
    SB_RUN(late_payment_received);
    SB_RUN(hindi_verb_agrees_with_the_amount);
    SB_RUN(payment_phrases_without_an_amount);
    SB_RUN(other_kinds_never_carry_an_amount);
    SB_RUN(alerts_never_sound_like_a_payment);
    SB_RUN(announce_lang_matches_announce);
    SB_RUN(announced_amount_decodes_to_the_same_number);
    SB_RUN(longest_lists_match_the_documented_maximums);
    SB_RUN(amount_out_of_range_is_refused);
    SB_RUN(bad_arguments_are_refused);
    SB_RUN(small_buffers_get_nothing_never_a_partial_list);
    SB_RUN(every_clip_in_the_table_is_used_by_something);
    return sb_test_end();
}
