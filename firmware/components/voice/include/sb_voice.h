/*
 * sb_voice.h - what the soundbox says: an amount in paise to the ordered
 * list of recorded clips to play, in English and in Hindi.
 *
 * Pure logic. No hardware, no allocation, no floating point. The platform
 * layer plays the clips one after another from the voice pack
 * (sb_voicepack.h) over I2S, with a short gap between clips.
 *
 * Nothing is synthesised on the device. Every word is a recording, named by
 * a clip ID. The list of clips, with the text to record, is the file
 * data/clips.tsv; sb_voice_clips.h and sb_voice_clips.c are generated from
 * it by firmware/tools/voicepack.py.
 *
 * How an amount is spoken
 * -----------------------
 * Indian numbering in both languages: crore (1,00,00,000), lakh (1,00,000),
 * thousand, hundred. The largest amount is SB_PAISE_HARD_MAX
 * (Rs 99,99,99,999.99); the smallest is one paisa. Zero cannot be spoken.
 *
 * English. Numbers 1 to 20 and the tens are one clip each; 21 to 99 are a
 * tens clip and a unit clip. No "and" inside a number.
 *     12550 paise  "one hundred" "twenty" "five" "rupees" "and" "fifty" "paise"
 *     100 paise    "one" "rupee"                 (singular for exactly one)
 *     50 paise     "fifty" "paise"               (no rupees: paise alone)
 *     101 paise    "one" "rupee" "and" "one" "paisa"
 *     12500000     "one" "lakh" "twenty" "five" "thousand" "rupees"
 * Paise are left out when they are zero.
 *
 * Hindi. Every number from 1 to 99 is its own clip (the words are
 * irregular). 100 is "ek sau", 1000 "ek hazaar", 1,00,000 "ek laakh".
 *     12550 paise  "ek" "sau" "pachchees" "rupaye" "pachaas" "paise"
 *     100 paise    "ek" "rupaya"                 (singular for exactly one)
 *     50 paise     "pachaas" "paise"
 * Rupees and paise follow each other with no joining word.
 *
 * How an announcement is put together
 * -----------------------------------
 *     English   "Payment received."  + amount
 *               "Late payment received."  + amount
 *     Hindi     amount + "praapt hue"          (received; "praapt hua" when
 *                                               the amount is exactly one
 *                                               rupee or exactly one paisa)
 *               "der se bhugtaan" + amount + "praapt hue"   (late payment)
 *     Repeat key  "Last payment."  + amount            (English)
 *               "pichhla bhugtaan" + amount             (Hindi)
 *               never the word "received": nobody has just paid
 * Every other announcement is one whole-sentence clip and never carries an
 * amount. With SB_LANG_MODE_EN_HI the English list comes first, then the
 * Hindi list.
 */
#ifndef SB_VOICE_H
#define SB_VOICE_H

#include "sb_types.h"
#include "sb_voice_clips.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A clip ID. 0 (SB_CLIP_NONE) is never a clip. The IDs are in sb_voice_clips.h. */
typedef uint16_t sb_clip_id_t;

/* One row of the clip table. */
typedef struct {
    sb_clip_id_t id;
    uint8_t lang;         /* sb_lang_t */
    const char *stem;     /* file name without ".wav", for example "hi_25" */
    const char *text;     /* what is said: English, or Hindi in Devanagari (UTF-8) */
    const char *translit; /* the same in Latin letters (ASCII) */
} sb_voice_clip_t;

/* The table, sorted by ID. Generated from data/clips.tsv. */
extern const sb_voice_clip_t sb_voice_clips[SB_VOICE_CLIP_COUNT];

/* The row for an ID, or NULL if the ID is not a clip. */
const sb_voice_clip_t *sb_voice_clip_find(sb_clip_id_t id);

/*
 * Most clips any list can hold. Proven by the host tests, which search for
 * the longest lists.
 *   English amount: 18  (99,99,99,999 rupees and 99 paise)
 *   Hindi amount:   12
 *   announcement:   19 in English, 14 in Hindi, 33 for English then Hindi
 */
#define SB_VOICE_AMOUNT_MAX_CLIPS 18u
#define SB_VOICE_ANNOUNCE_MAX_CLIPS 33u

/* What to announce. */
typedef enum {
    SB_VOICE_PAYMENT_RECEIVED = 0,  /* with the amount */
    SB_VOICE_LATE_PAYMENT_RECEIVED, /* with the amount */
    SB_VOICE_PAYMENT_FAILED,
    SB_VOICE_AMOUNT_MISMATCH,       /* "Amount mismatch. Check with customer." */
    SB_VOICE_UNMATCHED_PAYMENT,     /* a payment that matches no sale */
    SB_VOICE_USE_ADAPTER,           /* weak USB power (UP-008) */
    SB_VOICE_WIFI_CONNECTED,
    SB_VOICE_WIFI_NOT_CONNECTED,
    SB_VOICE_LAST_PAYMENT,          /* the Repeat key; with the amount */
    SB_VOICE_KIND_COUNT
} sb_voice_kind_t;

/*
 * Pass this as the amount of SB_VOICE_PAYMENT_RECEIVED,
 * SB_VOICE_LATE_PAYMENT_RECEIVED or SB_VOICE_LAST_PAYMENT to get the sentence
 * alone, with no amount.
 */
#define SB_VOICE_NO_AMOUNT UINT64_MAX

typedef enum {
    SB_VOICE_OK = 0,
    SB_VOICE_ERR_ARG,    /* NULL pointer, unknown language or kind */
    SB_VOICE_ERR_RANGE,  /* amount is zero or above SB_PAISE_HARD_MAX */
    SB_VOICE_ERR_NO_ROOM /* the list does not fit in cap */
} sb_voice_status_t;

/*
 * The clips that say an amount, without any sentence around it.
 * Writes at most cap IDs to out and their number to *count.
 * On any error nothing is written to out and *count is 0.
 */
sb_voice_status_t sb_voice_amount(sb_lang_t lang, sb_paise_t paise, sb_clip_id_t *out,
                                  size_t cap, size_t *count);

/*
 * The clips of one announcement in one language.
 * paise is used only by the three payment kinds: 1..SB_PAISE_HARD_MAX, or
 * SB_VOICE_NO_AMOUNT. The other kinds ignore it.
 * On any error nothing is written to out and *count is 0.
 */
sb_voice_status_t sb_voice_announce_lang(sb_voice_kind_t kind, sb_lang_t lang, sb_paise_t paise,
                                         sb_clip_id_t *out, size_t cap, size_t *count);

/*
 * The same for the language setting of the shop (cfg.lang): English, Hindi,
 * or English followed by Hindi. A buffer of SB_VOICE_ANNOUNCE_MAX_CLIPS
 * always fits.
 */
sb_voice_status_t sb_voice_announce(sb_voice_kind_t kind, sb_lang_mode_t mode, sb_paise_t paise,
                                    sb_clip_id_t *out, size_t cap, size_t *count);

#ifdef __cplusplus
}
#endif

#endif /* SB_VOICE_H */
