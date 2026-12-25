/* sb_announce.c - see sb_announce.h. */
#include "sb_announce.h"

#include <string.h>

#define CLIP_GAP_MS 40u

/* ---- the note ------------------------------------------------------- */

/* Bits 0-52: the message number, below 2^53 (protocol section 6). 56: running.
 * 57: weak. 58, 59: the level. 60-63: a mark. */
#define NOTE_MARK (UINT64_C(0xA) << 60)
#define NOTE_MARK_MASK (UINT64_C(0xF) << 60)
#define NOTE_RUNNING (UINT64_C(1) << 56)
#define NOTE_WEAK (UINT64_C(1) << 57)
#define NOTE_LEVEL_SHIFT 58u
#define NOTE_MSG_MASK ((UINT64_C(1) << 53) - 1u)

uint64_t sb_announce_pack(const sb_announce_note_t *note)
{
    return NOTE_MARK | ((uint64_t)(note->level & 3u) << NOTE_LEVEL_SHIFT) |
           (note->weak ? NOTE_WEAK : 0u) | (note->running ? NOTE_RUNNING : 0u) |
           (note->msg & NOTE_MSG_MASK);
}

void sb_announce_unpack(uint64_t packed, sb_announce_note_t *note)
{
    memset(note, 0, sizeof *note);
    if ((packed & NOTE_MARK_MASK) != NOTE_MARK) {
        return;
    }
    note->running = (packed & NOTE_RUNNING) != 0u;
    note->weak = (packed & NOTE_WEAK) != 0u;
    note->level = (uint8_t)((packed >> NOTE_LEVEL_SHIFT) & 3u);
    note->msg = packed & NOTE_MSG_MASK;
}

static void write_note(sb_announce_t *a)
{
    (void)a->io.note(a->io.ctx, sb_announce_pack(&a->note));
}

bool sb_announce_init(sb_announce_t *a, const sb_announce_io_t *io, uint64_t found,
                      uint64_t last_msg, sb_link_reset_t why)
{
    bool cut;

    memset(a, 0, sizeof *a);
    a->io = *io;
    a->weak = true; /* until the source has been read */
    sb_announce_unpack(found, &a->note);
    /* The number is stored before the note is taken back. */
    cut = a->note.running && !(a->note.msg != 0u && a->note.msg <= last_msg);
    if (cut) {
        if (a->note.level < SB_ANNOUNCE_LEVEL_SILENT) {
            a->note.level++;
        }
    } else if (why == SB_LINK_RESET_POWERON) {
        a->note.level = 0;
    }
    if (a->note.running) {
        a->note.running = false; /* counted once */
        write_note(a);
    }
    return cut && a->note.weak &&
           (why == SB_LINK_RESET_POWERON || why == SB_LINK_RESET_BROWNOUT);
}

static void set_level(sb_announce_t *a, uint8_t level)
{
    if (a->note.level != level) {
        a->note.level = level;
        write_note(a);
    }
}

/* ---- the next sound ------------------------------------------------- */

static void drop_first(sb_announce_t *a)
{
    a->count--;
    memmove(&a->waiting[0], &a->waiting[1], (size_t)a->count * sizeof a->waiting[0]);
    a->tries = 0;
    a->again_at = 0;
}

/* The screen takes over the first message. */
static void give_up_first(sb_announce_t *a)
{
    const sb_sale_announce_t what = a->waiting[0];

    drop_first(a);
    a->io.unheard(a->io.ctx, &what);
}

static void failed(sb_announce_t *a, bool message, sb_ms_t now)
{
    if (!message) {
        a->dead = true; /* a tone or a repeat is not tried again */
        return;
    }
    a->tries++;
    if (a->tries < (a->dead ? 1u : SB_ANNOUNCE_TRIES)) {
        a->again_at = now + SB_ANNOUNCE_RETRY_MS;
        return;
    }
    a->dead = true;
    give_up_first(a);
}

/* False: there is nothing to do now. */
static bool start_next(sb_announce_t *a, sb_ms_t now)
{
    sb_announce_sound_t next;
    bool message = a->count > 0u;

    memset(&next, 0, sizeof next);
    if (a->playing || a->stopped || now < a->again_at || (message && !a->known)) {
        return false;
    }
    if (message) {
        next.what = a->waiting[0];
    } else if (a->has_repeat) {
        next.what = a->repeat;
        a->has_repeat = false;
    } else if (a->has_signal) {
        next.signal_only = true;
        next.signal = a->signal;
        a->has_signal = false;
    } else {
        return false;
    }
    if (a->note.level >= SB_ANNOUNCE_LEVEL_SILENT) {
        if (message) {
            give_up_first(a);
        }
        return true;
    }
    a->note.running = true;
    a->note.weak = a->weak;
    a->note.msg = next.what.msg;
    write_note(a);
    a->playing_message = message;
    a->playing = a->io.play(a->io.ctx, &next, sb_announce_limits(a));
    if (!a->playing) {
        a->note.running = false;
        write_note(a);
        failed(a, message, now);
    }
    return true;
}

void sb_announce_tick(sb_announce_t *a, sb_ms_t now)
{
    while (start_next(a, now)) {
    }
}

void sb_announce_settings(sb_announce_t *a, sb_lang_mode_t lang, bool test)
{
    unsigned i;

    for (i = 0; !a->known && i < a->count; i++) {
        a->waiting[i].lang = lang;
        a->waiting[i].test = test;
    }
    a->known = true;
}

bool sb_announce_message(sb_announce_t *a, const sb_sale_announce_t *what)
{
    a->has_repeat = false;
    a->has_signal = false;
    if (a->count >= SB_ANNOUNCE_MAX) {
        return false;
    }
    a->waiting[a->count++] = *what;
    return true;
}

bool sb_announce_repeat(sb_announce_t *a, const sb_sale_announce_t *what)
{
    if (a->count > 0u) {
        return false;
    }
    a->repeat = *what;
    a->repeat.repeat = true;
    a->repeat.msg = 0;
    a->has_repeat = true;
    return true;
}

bool sb_announce_signal(sb_announce_t *a, sb_sound_signal_t signal)
{
    if (a->count > 0u) {
        return false;
    }
    a->signal = signal;
    a->has_signal = true;
    return true;
}

/* ---- what became of it ---------------------------------------------- */

void sb_announce_done(sb_announce_t *a, bool heard, sb_ms_t now)
{
    bool message = a->playing_message;

    if (!a->playing) {
        return;
    }
    a->playing = false;
    if (heard) {
        a->dead = false;
        if (message) {
            uint64_t msg = a->waiting[0].msg;

            drop_first(a);
            /* First the number, then the note: a cut in between finds a note
             * for a message that is stored, and does not count it. */
            a->io.handled(a->io.ctx, msg);
        }
        if (!a->weak) {
            a->note.level = 0;
        }
    }
    a->note.running = false;
    write_note(a);
    if (!heard) {
        failed(a, message, now);
    }
}

void sb_announce_confirmed(sb_announce_t *a)
{
    if (a->note.level >= SB_ANNOUNCE_LEVEL_SILENT) {
        set_level(a, SB_ANNOUNCE_LEVEL_SILENT - 1u);
    }
}

void sb_announce_weak(sb_announce_t *a, bool weak)
{
    a->weak = weak;
    if (a->playing) {
        if (a->note.weak != weak) {
            a->note.weak = weak;
            write_note(a);
        }
    } else if (!weak && a->note.weak) {
        set_level(a, 0); /* the trouble was the other source's */
    }
}

void sb_announce_stop(sb_announce_t *a)
{
    a->stopped = true;
    if (a->playing) {
        a->playing = false;
        a->note.running = false;
        write_note(a);
    }
}

bool sb_announce_busy(const sb_announce_t *a)
{
    return !a->stopped && (a->playing || a->count > 0u || a->has_repeat || a->has_signal);
}

bool sb_announce_silent(const sb_announce_t *a)
{
    return a->dead || a->note.level >= SB_ANNOUNCE_LEVEL_SILENT;
}

sb_announce_limits_t sb_announce_limits(const sb_announce_t *a)
{
    return a->note.level == 0u   ? SB_ANNOUNCE_NORMAL
           : a->note.level == 1u ? SB_ANNOUNCE_CAREFUL
                                 : SB_ANNOUNCE_LOWEST;
}

/* ---- from an announcement to samples -------------------------------- */

static sb_sound_signal_t signal_of(const sb_sale_announce_t *what)
{
    switch (what->kind) {
    case SB_SALE_SAY_PAYMENT:
        return what->repeat || what->test ? SB_SOUND_NOTICE : SB_SOUND_PAID;
    case SB_SALE_SAY_LATE_PAYMENT:
        return what->repeat || what->test ? SB_SOUND_NOTICE : SB_SOUND_LATE;
    case SB_SALE_SAY_ALERT_MISMATCH:
    case SB_SALE_SAY_ALERT_ORPHAN:
    case SB_SALE_SAY_MISMATCH: return SB_SOUND_ALERT;
    case SB_SALE_SAY_NONE:
    case SB_SALE_SAY_LAST:
    default: return SB_SOUND_NOTICE;
    }
}

unsigned sb_announce_compose(sb_sound_t *out, const sb_announce_sound_t *sound,
                             const sb_voicepack_t *pack)
{
    sb_clip_id_t ids[SB_SALE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;
    size_t i;

    sb_sound_clear(out);
    if (sound->signal_only) {
        (void)sb_sound_add_signal(out, sound->signal);
        return 0;
    }
    (void)sb_sound_add_signal(out, signal_of(&sound->what));
    if (!sb_sale_announce_clips(&sound->what, ids, SB_SALE_ANNOUNCE_MAX_CLIPS, &n) || n == 0u ||
        pack == NULL || pack->base == NULL || !sb_voicepack_has_all(pack, ids, n)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        const uint8_t *pcm;
        uint32_t bytes;

        if (!sb_voicepack_find(pack, ids[i], &pcm, &bytes) ||
            (i > 0u && !sb_sound_add_gap(out, CLIP_GAP_MS)) ||
            !sb_sound_add_clip(out, pcm, bytes)) {
            sb_sound_clear(out); /* no part of a sentence */
            (void)sb_sound_add_signal(out, signal_of(&sound->what));
            return 0;
        }
    }
    return (unsigned)n;
}
