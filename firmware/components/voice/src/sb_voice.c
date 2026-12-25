/*
 * sb_voice.c - amounts and announcements as lists of clip IDs.
 * The grammar is described in sb_voice.h.
 */
#include "sb_voice.h"

#include <string.h>

/* The number-word clips are found by arithmetic: the IDs must line up. */
_Static_assert(SB_CLIP_EN_1 == SB_CLIP_EN_BASE + 1, "English number clips are base + n");
_Static_assert(SB_CLIP_EN_20 == SB_CLIP_EN_BASE + 20, "English number clips are base + n");
_Static_assert(SB_CLIP_EN_90 == SB_CLIP_EN_BASE + 90, "English tens clips are base + n");
_Static_assert(SB_CLIP_HI_1 == SB_CLIP_HI_BASE + 1, "Hindi number clips are base + n");
_Static_assert(SB_CLIP_HI_99 == SB_CLIP_HI_BASE + 99, "Hindi number clips are base + n");
_Static_assert(SB_CLIP_ID_LIMIT <= 65536, "clip IDs must fit sb_clip_id_t");
_Static_assert(SB_PAISE_HARD_MAX == UINT64_C(99999999999),
               "the grammar handles at most 99 crore: two digits in the crore group");

/* A list being built. It can never be written past its end. */
typedef struct {
    sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n;
    bool overflow;
} seq_t;

static void put(seq_t *s, int id)
{
    if (s->n >= SB_VOICE_ANNOUNCE_MAX_CLIPS) {
        s->overflow = true;
        return;
    }
    s->ids[s->n++] = (sb_clip_id_t)id;
}

/* English, n = 1..99: one clip up to 20 and for whole tens, else two. */
static void en_two_digits(seq_t *s, uint32_t n)
{
    if (n <= 20u || n % 10u == 0u) {
        put(s, SB_CLIP_EN_BASE + (int)n);
    } else {
        put(s, SB_CLIP_EN_BASE + (int)(n - n % 10u));
        put(s, SB_CLIP_EN_BASE + (int)(n % 10u));
    }
}

/* Hindi, n = 1..99: always one clip. */
static void hi_two_digits(seq_t *s, uint32_t n)
{
    put(s, SB_CLIP_HI_BASE + (int)n);
}

typedef struct {
    void (*two_digits)(seq_t *s, uint32_t n);
    int crore, lakh, thousand, hundred;
    int rupees, rupee, paise, paisa;
    int and_clip; /* SB_CLIP_NONE: rupees and paise follow with no joining word */
} words_t;

static const words_t WORDS[SB_LANG_COUNT] = {
    [SB_LANG_EN] = { en_two_digits, SB_CLIP_EN_CRORE, SB_CLIP_EN_LAKH, SB_CLIP_EN_THOUSAND,
                     SB_CLIP_EN_HUNDRED, SB_CLIP_EN_RUPEES, SB_CLIP_EN_RUPEE, SB_CLIP_EN_PAISE,
                     SB_CLIP_EN_PAISA, SB_CLIP_EN_AND },
    [SB_LANG_HI] = { hi_two_digits, SB_CLIP_HI_KAROD, SB_CLIP_HI_LAAKH, SB_CLIP_HI_HAZAAR,
                     SB_CLIP_HI_SAU, SB_CLIP_HI_RUPAYE, SB_CLIP_HI_RUPAYA, SB_CLIP_HI_PAISE,
                     SB_CLIP_HI_PAISA, SB_CLIP_NONE },
};

/* A whole number 1..999 999 999 in Indian numbering. */
static void say_number(seq_t *s, const words_t *w, uint32_t n)
{
    uint32_t crore = n / 10000000u;         /* 0..99 */
    uint32_t lakh = (n / 100000u) % 100u;   /* 0..99 */
    uint32_t thousand = (n / 1000u) % 100u; /* 0..99 */
    uint32_t hundred = (n / 100u) % 10u;    /* 0..9 */
    uint32_t rest = n % 100u;               /* 0..99 */

    if (crore != 0u) {
        w->two_digits(s, crore);
        put(s, w->crore);
    }
    if (lakh != 0u) {
        w->two_digits(s, lakh);
        put(s, w->lakh);
    }
    if (thousand != 0u) {
        w->two_digits(s, thousand);
        put(s, w->thousand);
    }
    if (hundred != 0u) {
        w->two_digits(s, hundred);
        put(s, w->hundred);
    }
    if (rest != 0u) {
        w->two_digits(s, rest);
    }
}

/* paise must be 1..SB_PAISE_HARD_MAX. */
static void say_amount(seq_t *s, sb_lang_t lang, sb_paise_t paise)
{
    const words_t *w = &WORDS[lang];
    uint32_t rupees = (uint32_t)(paise / 100u); /* <= 999 999 999 */
    uint32_t p = (uint32_t)(paise % 100u);

    if (rupees != 0u) {
        say_number(s, w, rupees);
        put(s, rupees == 1u ? w->rupee : w->rupees);
    }
    if (p != 0u) {
        if (rupees != 0u && w->and_clip != SB_CLIP_NONE) {
            put(s, w->and_clip);
        }
        w->two_digits(s, p);
        put(s, p == 1u ? w->paisa : w->paise);
    }
}

static bool lang_ok(sb_lang_t lang)
{
    return lang == SB_LANG_EN || lang == SB_LANG_HI;
}

static bool amount_ok(sb_paise_t paise)
{
    return paise >= 1u && paise <= SB_PAISE_HARD_MAX;
}

/* Copy a finished list out, or report why not. */
static sb_voice_status_t finish(const seq_t *s, sb_clip_id_t *out, size_t cap, size_t *count)
{
    if (s->overflow || s->n > cap) {
        return SB_VOICE_ERR_NO_ROOM;
    }
    memcpy(out, s->ids, s->n * sizeof s->ids[0]);
    *count = s->n;
    return SB_VOICE_OK;
}

sb_voice_status_t sb_voice_amount(sb_lang_t lang, sb_paise_t paise, sb_clip_id_t *out,
                                  size_t cap, size_t *count)
{
    seq_t s;

    if (count != NULL) {
        *count = 0;
    }
    if (out == NULL || count == NULL || !lang_ok(lang)) {
        return SB_VOICE_ERR_ARG;
    }
    if (!amount_ok(paise)) {
        return SB_VOICE_ERR_RANGE;
    }
    s.n = 0;
    s.overflow = false;
    say_amount(&s, lang, paise);
    return finish(&s, out, cap, count);
}

/* The whole-sentence clip of each kind, per language. */
static const sb_clip_id_t PHRASE[SB_VOICE_KIND_COUNT][SB_LANG_COUNT] = {
    [SB_VOICE_PAYMENT_RECEIVED] = { SB_CLIP_EN_PAYMENT_RECEIVED, SB_CLIP_HI_PAYMENT_RECEIVED },
    [SB_VOICE_LATE_PAYMENT_RECEIVED] = { SB_CLIP_EN_LATE_PAYMENT_RECEIVED,
                                         SB_CLIP_HI_LATE_PAYMENT_RECEIVED },
    [SB_VOICE_PAYMENT_FAILED] = { SB_CLIP_EN_PAYMENT_FAILED, SB_CLIP_HI_PAYMENT_FAILED },
    [SB_VOICE_AMOUNT_MISMATCH] = { SB_CLIP_EN_AMOUNT_MISMATCH, SB_CLIP_HI_AMOUNT_MISMATCH },
    [SB_VOICE_UNMATCHED_PAYMENT] = { SB_CLIP_EN_UNMATCHED_PAYMENT,
                                     SB_CLIP_HI_UNMATCHED_PAYMENT },
    [SB_VOICE_USE_ADAPTER] = { SB_CLIP_EN_USE_ADAPTER, SB_CLIP_HI_USE_ADAPTER },
    [SB_VOICE_WIFI_CONNECTED] = { SB_CLIP_EN_WIFI_CONNECTED, SB_CLIP_HI_WIFI_CONNECTED },
    [SB_VOICE_WIFI_NOT_CONNECTED] = { SB_CLIP_EN_WIFI_NOT_CONNECTED,
                                      SB_CLIP_HI_WIFI_NOT_CONNECTED },
    [SB_VOICE_LAST_PAYMENT] = { SB_CLIP_EN_LAST_PAYMENT, SB_CLIP_HI_LAST_PAYMENT },
};

static bool kind_ok(sb_voice_kind_t kind)
{
    return (int)kind >= 0 && (int)kind < (int)SB_VOICE_KIND_COUNT;
}

static bool kind_has_amount(sb_voice_kind_t kind)
{
    return kind == SB_VOICE_PAYMENT_RECEIVED || kind == SB_VOICE_LATE_PAYMENT_RECEIVED ||
           kind == SB_VOICE_LAST_PAYMENT;
}

/* Arguments are already checked. */
static void say_announcement(seq_t *s, sb_voice_kind_t kind, sb_lang_t lang, sb_paise_t paise)
{
    if (!kind_has_amount(kind) || paise == SB_VOICE_NO_AMOUNT) {
        put(s, PHRASE[kind][lang]);
        return;
    }
    if (lang == SB_LANG_EN) {
        /* "Payment received." then the amount. */
        put(s, PHRASE[kind][SB_LANG_EN]);
        say_amount(s, SB_LANG_EN, paise);
    } else if (kind == SB_VOICE_LAST_PAYMENT) {
        put(s, PHRASE[kind][SB_LANG_HI]);
        say_amount(s, SB_LANG_HI, paise);
    } else {
        /* The amount, then "received". The verb is singular only when the
         * amount is exactly one rupee or exactly one paisa. */
        if (kind == SB_VOICE_LATE_PAYMENT_RECEIVED) {
            put(s, SB_CLIP_HI_LATE_PAYMENT);
        }
        say_amount(s, SB_LANG_HI, paise);
        put(s, (paise == 100u || paise == 1u) ? SB_CLIP_HI_PRAAPT_HUA : SB_CLIP_HI_PRAAPT_HUE);
    }
}

static sb_voice_status_t check_announce_args(sb_voice_kind_t kind, sb_paise_t paise,
                                             const sb_clip_id_t *out, size_t *count)
{
    if (count != NULL) {
        *count = 0;
    }
    if (out == NULL || count == NULL || !kind_ok(kind)) {
        return SB_VOICE_ERR_ARG;
    }
    if (kind_has_amount(kind) && paise != SB_VOICE_NO_AMOUNT && !amount_ok(paise)) {
        return SB_VOICE_ERR_RANGE;
    }
    return SB_VOICE_OK;
}

sb_voice_status_t sb_voice_announce_lang(sb_voice_kind_t kind, sb_lang_t lang, sb_paise_t paise,
                                         sb_clip_id_t *out, size_t cap, size_t *count)
{
    seq_t s;
    sb_voice_status_t st = check_announce_args(kind, paise, out, count);

    if (st != SB_VOICE_OK) {
        return st;
    }
    if (!lang_ok(lang)) {
        return SB_VOICE_ERR_ARG;
    }
    s.n = 0;
    s.overflow = false;
    say_announcement(&s, kind, lang, paise);
    return finish(&s, out, cap, count);
}

sb_voice_status_t sb_voice_announce(sb_voice_kind_t kind, sb_lang_mode_t mode, sb_paise_t paise,
                                    sb_clip_id_t *out, size_t cap, size_t *count)
{
    seq_t s;
    sb_voice_status_t st = check_announce_args(kind, paise, out, count);

    if (st != SB_VOICE_OK) {
        return st;
    }
    if (mode != SB_LANG_MODE_EN && mode != SB_LANG_MODE_HI && mode != SB_LANG_MODE_EN_HI) {
        return SB_VOICE_ERR_ARG;
    }
    s.n = 0;
    s.overflow = false;
    if (mode != SB_LANG_MODE_HI) {
        say_announcement(&s, kind, SB_LANG_EN, paise);
    }
    if (mode != SB_LANG_MODE_EN) {
        say_announcement(&s, kind, SB_LANG_HI, paise);
    }
    return finish(&s, out, cap, count);
}

const sb_voice_clip_t *sb_voice_clip_find(sb_clip_id_t id)
{
    size_t lo = 0;
    size_t hi = SB_VOICE_CLIP_COUNT;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (sb_voice_clips[mid].id == id) {
            return &sb_voice_clips[mid];
        }
        if (sb_voice_clips[mid].id < id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}
