/*
 * sb_announce.h - which sound comes next, and what became of it.
 *
 * It stands between the sale and the speaker:
 *
 *   sale  -- message, repeat -->  sb_announce  -- play -->  speaker
 *   link  <-- handled ----------              <-- done ---
 *
 * What it guarantees:
 *
 *   - A message (sale.paid, alert) counts as handled when the speaker has
 *     reported the end of its sound (protocol section 6). A sound that was
 *     cut short, or never started, does not count.
 *   - Messages play in the order they came. At most one repeat and one signal
 *     wait. A message throws both away and is next in line; the sound that is
 *     playing is finished first.
 *   - A speaker that does not play is tried SB_ANNOUNCE_TRIES times, one
 *     second apart. Then "unheard" gives the message to the screen, where a
 *     key confirms it. The messages after it are tried once each, until a
 *     sound succeeds.
 *   - After a start, no message is played before the shop's settings are known.
 *     The server sends waiting payments before "ready", and only "ready" says
 *     whether the gateway is a test one: a test payment must not sound real.
 *
 * The note in the flash. On a weak supply the sound itself can cause the
 * restart, and an unheard message is sent again: announce, voltage dip,
 * restart, announce, for ever. The chip cannot tell such a restart from
 * switching on. So a note is written before each sound and taken back after
 * it. A note found at start-up means "restarted during a sound", and each one
 * in a row makes the next try easier on the supply:
 *
 *   level 0  no trouble
 *   level 1  the careful limits (design record, F2)
 *   level 2  the lowest volume, and the backlight off during the sound
 *   level 3  no sound: the message is on the screen until a key confirms it.
 *            The key goes back to level 2.
 *
 * Back to 0: a sound was heard on a strong source, a strong source is found
 * after trouble on a weak one, or the device was switched on without a note.
 * On a weak source the level that worked stays.
 *
 * No hardware calls and no memory allocation. One task only.
 */
#ifndef SB_ANNOUNCE_H
#define SB_ANNOUNCE_H

#include "sb_link.h"
#include "sb_sale.h"
#include "sb_sound.h"
#include "sb_types.h"
#include "sb_voicepack.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_ANNOUNCE_MAX SB_LINK_WAITING_MAX
#define SB_ANNOUNCE_TRIES 3u
#define SB_ANNOUNCE_RETRY_MS 1000u
#define SB_ANNOUNCE_LEVEL_SILENT 3u

/* One sound for the speaker. */
typedef struct {
    bool signal_only;
    sb_sound_signal_t signal; /* signal_only */
    sb_sale_announce_t what;  /* otherwise */
} sb_announce_sound_t;

/* What is in the flash. All zero: no note was ever written. */
typedef struct {
    bool running;  /* a sound was playing when this was written */
    uint8_t level; /* 0 .. SB_ANNOUNCE_LEVEL_SILENT */
    bool weak;     /* the source was not known to be strong */
    uint64_t msg;  /* the message being announced; 0: none */
} sb_announce_note_t;

/* The note as one number, so that the flash holds the old one or the new one
 * and never half of each. From a number that is no note: all zero. */
uint64_t sb_announce_pack(const sb_announce_note_t *note);
void sb_announce_unpack(uint64_t packed, sb_announce_note_t *note);

/* What the supply must bear during the next sound. */
typedef enum {
    SB_ANNOUNCE_NORMAL = 0, /* the limits of the power class */
    SB_ANNOUNCE_CAREFUL,    /* level 1 */
    SB_ANNOUNCE_LOWEST      /* level 2 and 3 */
} sb_announce_limits_t;

typedef struct {
    void *ctx; /* passed to every callback */
    /* Start this sound. False: the speaker cannot. Otherwise sb_announce_done
     * must follow, and not from inside this call. */
    bool (*play)(void *ctx, const sb_announce_sound_t *sound, sb_announce_limits_t limits);
    /* Write the note to the flash. The sound plays even when that fails. */
    bool (*note)(void *ctx, uint64_t packed);
    /* The message was heard to its end. */
    void (*handled)(void *ctx, uint64_t msg);
    /* It will not be: show it until a key confirms it. */
    void (*unheard)(void *ctx, const sb_sale_announce_t *what);
} sb_announce_io_t;

typedef struct {
    sb_announce_io_t io;
    sb_announce_note_t note;
    bool weak;

    sb_sale_announce_t waiting[SB_ANNOUNCE_MAX]; /* the first may be playing */
    uint8_t count;
    bool has_repeat;
    sb_sale_announce_t repeat;
    bool has_signal;
    sb_sound_signal_t signal;

    bool playing;
    bool playing_message; /* it is waiting[0] */
    unsigned tries;
    sb_ms_t again_at;
    bool dead;    /* the speaker has failed; cleared by a sound that succeeds */
    bool stopped; /* a planned restart is near */
    bool known;   /* sb_announce_settings was called */
} sb_announce_t;

/*
 * found: the note from the flash. last_msg: the highest message number that is
 * stored as handled. why: the reason for this start.
 *
 * Returns true if the supply must have failed during a sound: there is a note
 * from a weak source, and the device came up as from switching on.
 */
bool sb_announce_init(sb_announce_t *a, const sb_announce_io_t *io, uint64_t found,
                      uint64_t last_msg, sb_link_reset_t why);

/* The next three only put it in line, and call nothing back: the sale can call
 * them while it works on a message. sb_announce_tick starts the sound. */

/* Language and test mark of the shop, from "ready". The first call lets the
 * messages play, and corrects those that came before it. */
void sb_announce_settings(sb_announce_t *a, sb_lang_mode_t lang, bool test);

/* A message to announce. what->msg is its number. False only when the list is
 * full, which the link prevents: it holds the same number of messages. */
bool sb_announce_message(sb_announce_t *a, const sb_sale_announce_t *what);
/* The Repeat key. The newest takes the place of the one before. False, and
 * nothing happens, while a message waits or plays. */
bool sb_announce_repeat(sb_announce_t *a, const sb_sale_announce_t *what);
/* A tone: volume test, set-up finished, a fault. As sb_announce_repeat. */
bool sb_announce_signal(sb_announce_t *a, sb_sound_signal_t signal);

/* The USB source: weak is anything not known to give 1.5 A or more. */
void sb_announce_weak(sb_announce_t *a, bool weak);

/* The sound given to play has ended. heard: every sample of it went out. */
void sb_announce_done(sb_announce_t *a, bool heard, sb_ms_t now);
/* A key has confirmed a message that was given to unheard. */
void sb_announce_confirmed(sb_announce_t *a);

/* After every event, and at least every 50 ms. */
void sb_announce_tick(sb_announce_t *a, sb_ms_t now);

/* Before a planned restart: no new sound, and no note stays behind. What was
 * not heard to its end is sent again by the server. */
void sb_announce_stop(sb_announce_t *a);

/* A sound plays or waits. A planned restart waits for it. */
bool sb_announce_busy(const sb_announce_t *a);
/* The screen must say that there is no sound. */
bool sb_announce_silent(const sb_announce_t *a);
sb_announce_limits_t sb_announce_limits(const sb_announce_t *a);

/*
 * The samples of a sound: a tone, then the words, if the voice pack (NULL:
 * there is none) has every one of them. A sentence with a missing word could
 * be a wrong amount, a repeat without its mark, or a test payment that sounds
 * real, so then the tone is alone. Returns the number of clips.
 *
 * The success tones are for real payments that have just come in. A repeat and
 * a payment through a test gateway get the notice tone.
 */
unsigned sb_announce_compose(sb_sound_t *out, const sb_announce_sound_t *sound,
                             const sb_voicepack_t *pack);

#ifdef __cplusplus
}
#endif

#endif /* SB_ANNOUNCE_H */
