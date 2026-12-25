/*
 * test_announce.c - which sound comes next, what counts as heard, and the note
 * in the flash that finds restarts during a sound (sb_announce.h).
 *
 * The fake speaker plays one sound at a time; the test ends it. The fake flash
 * holds the last note. "restart" is a new sb_announce_t that is given the note.
 */
#include "sb_announce.h"
#include "sb_test.h"
#include "voice_test_pack.h"

#define MAX_LOG 256u

typedef struct {
    sb_announce_t a;
    sb_ms_t now;
    bool speaker_ok; /* what play returns */
    bool playing;
    sb_announce_sound_t sound; /* the last one started */
    sb_announce_limits_t limits;
    unsigned plays;
    uint64_t flash; /* the note */
    bool note_was_there; /* when the last sound started */
    unsigned notes;
    uint64_t handled[MAX_LOG];
    unsigned handled_n;
    uint64_t unheard[MAX_LOG];
    unsigned unheard_n;
} fx_t;

static fx_t F;

static bool fx_play(void *ctx, const sb_announce_sound_t *sound, sb_announce_limits_t limits)
{
    fx_t *f = (fx_t *)ctx;
    sb_announce_note_t n;

    f->plays++;
    if (!f->speaker_ok) {
        return false;
    }
    SB_CHECK(!f->playing);
    sb_announce_unpack(f->flash, &n);
    f->note_was_there = n.running;
    f->sound = *sound;
    f->limits = limits;
    f->playing = true;
    return true;
}

static bool fx_note(void *ctx, uint64_t packed)
{
    fx_t *f = (fx_t *)ctx;

    f->flash = packed;
    f->notes++;
    return true;
}

static void fx_handled(void *ctx, uint64_t msg)
{
    fx_t *f = (fx_t *)ctx;

    f->handled[f->handled_n++ % MAX_LOG] = msg;
}

static void fx_unheard(void *ctx, const sb_sale_announce_t *what)
{
    fx_t *f = (fx_t *)ctx;

    f->unheard[f->unheard_n++ % MAX_LOG] = what->msg;
}

/* A start with this note in the flash; last: the highest number stored. */
static bool start(fx_t *f, uint64_t flash, uint64_t last, sb_link_reset_t why)
{
    sb_announce_io_t io;
    bool low;

    memset(f, 0, sizeof *f);
    memset(&io, 0, sizeof io);
    f->now = 1000;
    f->speaker_ok = true;
    f->flash = flash;
    io.ctx = f;
    io.play = fx_play;
    io.note = fx_note;
    io.handled = fx_handled;
    io.unheard = fx_unheard;
    low = sb_announce_init(&f->a, &io, flash, last, why);
    sb_announce_settings(&f->a, SB_LANG_MODE_EN, false);
    return low;
}

static void tick(fx_t *f)
{
    sb_announce_tick(&f->a, f->now);
}

static void message(fx_t *f, uint64_t msg)
{
    sb_sale_announce_t what;

    memset(&what, 0, sizeof what);
    what.kind = SB_SALE_SAY_PAYMENT;
    what.amount = msg * 100u;
    what.voice = true;
    what.speak_amount = true;
    what.msg = msg;
    SB_CHECK(sb_announce_message(&f->a, &what));
    tick(f);
}

static bool repeat(fx_t *f)
{
    sb_sale_announce_t what;
    bool ok;

    memset(&what, 0, sizeof what);
    what.kind = SB_SALE_SAY_PAYMENT;
    what.amount = 777;
    what.voice = true;
    what.speak_amount = true;
    ok = sb_announce_repeat(&f->a, &what);
    tick(f);
    return ok;
}

/* The sound ends. */
static void end(fx_t *f, bool heard)
{
    f->playing = false;
    sb_announce_done(&f->a, heard, f->now);
    tick(f);
}

static void later(fx_t *f, sb_ms_t ms)
{
    f->now += ms;
    tick(f);
}

static uint8_t level_in_flash(const fx_t *f)
{
    sb_announce_note_t n;

    sb_announce_unpack(f->flash, &n);
    return n.level;
}

/* ---- finding 1: handled means heard ----------------------------------- */

SB_TEST(handled_only_when_the_sound_has_ended)
{
    fx_t *f = &F;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    SB_CHECK(f->playing);
    SB_CHECK_EQ_U(f->sound.what.msg, 7);
    later(f, 3200);
    SB_CHECK_EQ_U(f->handled_n, 0);
    end(f, true);
    SB_REQUIRE(f->handled_n == 1);
    SB_CHECK_EQ_U(f->handled[0], 7);
    SB_CHECK(!sb_announce_busy(&f->a));
    end(f, true); /* a second report changes nothing */
    SB_CHECK_EQ_U(f->handled_n, 1);
}

SB_TEST(messages_play_in_order)
{
    fx_t *f = &F;
    uint64_t i;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    for (i = 1; i <= SB_ANNOUNCE_MAX; i++) {
        message(f, i);
    }
    SB_CHECK_EQ_U(f->plays, 1);
    for (i = 1; i <= SB_ANNOUNCE_MAX; i++) {
        SB_CHECK(f->playing);
        SB_CHECK_EQ_U(f->sound.what.msg, i);
        end(f, true);
        SB_CHECK_EQ_U(f->handled_n, i);
        SB_CHECK_EQ_U(f->handled[i - 1u], i);
    }
    SB_CHECK(!f->playing);
}

SB_TEST(the_list_holds_as_many_as_the_link)
{
    fx_t *f = &F;
    sb_sale_announce_t what;
    uint64_t i;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    for (i = 1; i <= SB_LINK_WAITING_MAX; i++) {
        message(f, i);
    }
    memset(&what, 0, sizeof what);
    what.msg = i;
    SB_CHECK(!sb_announce_message(&f->a, &what));
}

SB_TEST(cut_short_is_tried_three_times_then_shown)
{
    fx_t *f = &F;
    unsigned i;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    message(f, 8);
    for (i = 1; i < SB_ANNOUNCE_TRIES; i++) {
        SB_CHECK_EQ_U(f->plays, i);
        end(f, false);
        SB_CHECK(!f->playing);
        SB_CHECK_EQ_U(f->unheard_n, 0);
        SB_CHECK(!sb_announce_silent(&f->a));
        later(f, SB_ANNOUNCE_RETRY_MS - 1u);
        SB_CHECK(!f->playing);
        later(f, 1);
        SB_CHECK(f->playing);
        SB_CHECK_EQ_U(f->sound.what.msg, 7);
    }
    end(f, false);
    SB_CHECK_EQ_U(f->handled_n, 0); /* never acknowledged in silence */
    SB_REQUIRE(f->unheard_n == 1);
    SB_CHECK_EQ_U(f->unheard[0], 7);
    SB_CHECK(sb_announce_silent(&f->a));
    /* The next one gets one try; a sound that works ends the trouble. */
    SB_CHECK(f->playing);
    SB_CHECK_EQ_U(f->sound.what.msg, 8);
    end(f, true);
    SB_CHECK_EQ_U(f->handled_n, 1);
    SB_CHECK(!sb_announce_silent(&f->a));
}

SB_TEST(a_dead_speaker_never_blocks_the_shop)
{
    fx_t *f = &F;
    uint64_t i;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    f->speaker_ok = false;
    message(f, 1);
    later(f, SB_ANNOUNCE_RETRY_MS);
    later(f, SB_ANNOUNCE_RETRY_MS);
    SB_CHECK_EQ_U(f->unheard_n, 1);
    for (i = 2; i <= 100u; i++) {
        message(f, i);
        SB_CHECK_EQ_U(f->unheard_n, i); /* at once: on the screen */
    }
    SB_CHECK_EQ_U(f->handled_n, 0);
    SB_CHECK(sb_announce_silent(&f->a));
    SB_CHECK(!sb_announce_busy(&f->a));
    /* No note may stay behind: this was no restart. */
    SB_CHECK_EQ_U(level_in_flash(f), 0);
    SB_CHECK(!start(f, f->flash, 0, SB_LINK_RESET_POWERON));
    SB_CHECK_EQ_U(f->a.note.level, 0);
}

/* After a start the server sends waiting payments first, then "ready". */
SB_TEST(nothing_is_said_before_the_settings_are_known)
{
    fx_t *f = &F;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    f->a.known = false; /* as after sb_announce_init */
    message(f, 7);
    message(f, 8);
    later(f, 5000);
    SB_CHECK_EQ_U(f->plays, 0);
    SB_CHECK(sb_announce_busy(&f->a));
    sb_announce_settings(&f->a, SB_LANG_MODE_HI, true);
    tick(f);
    SB_CHECK(f->playing && f->sound.what.test);
    SB_CHECK_EQ_I(f->sound.what.lang, SB_LANG_MODE_HI);
    end(f, true);
    SB_CHECK(f->playing && f->sound.what.test);
    end(f, true);
    SB_CHECK_EQ_U(f->handled_n, 2);
    /* Later calls do not touch what waits: the sale has marked it. */
    message(f, 9);
    message(f, 10);
    sb_announce_settings(&f->a, SB_LANG_MODE_EN, true);
    end(f, true);
    SB_CHECK(f->playing && !f->sound.what.test);
}

/* ---- finding 3: Repeat never delays a payment -------------------------- */

SB_TEST(one_repeat_waits_and_a_payment_goes_first)
{
    fx_t *f = &F;
    unsigned i;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    for (i = 0; i < 13u; i++) {
        SB_CHECK(repeat(f));
        SB_CHECK(sb_announce_signal(&f->a, SB_SOUND_NOTICE));
    }
    SB_CHECK_EQ_U(f->plays, 1);
    SB_CHECK(f->sound.what.repeat);
    message(f, 7);
    SB_CHECK_EQ_U(f->plays, 1); /* the one that plays is finished */
    end(f, true);
    SB_CHECK_EQ_U(f->handled_n, 0); /* it was not the payment */
    SB_CHECK(f->playing);
    SB_CHECK_EQ_U(f->sound.what.msg, 7);
    /* While a payment waits or plays, Repeat does nothing. */
    SB_CHECK(!repeat(f));
    SB_CHECK(!sb_announce_signal(&f->a, SB_SOUND_NOTICE));
    end(f, true);
    SB_CHECK_EQ_U(f->handled_n, 1);
    SB_CHECK(!f->playing); /* the waiting repeat and tone are gone */
    SB_CHECK_EQ_U(f->plays, 2);

    /* Without a payment: the last press only. */
    for (i = 0; i < 5u; i++) {
        SB_CHECK(repeat(f));
    }
    end(f, true);
    SB_CHECK(f->playing);
    end(f, true);
    SB_CHECK(!f->playing);
    SB_CHECK_EQ_U(f->plays, 4);
    /* A repeat that fails is not tried again. */
    SB_CHECK(repeat(f));
    end(f, false);
    later(f, 10000);
    SB_CHECK_EQ_U(f->plays, 5);
    SB_CHECK_EQ_U(f->unheard_n, 0);
}

/* ---- finding 4: restarts during a sound -------------------------------- */

SB_TEST(note_packs_and_unpacks)
{
    static const uint64_t not_a_note[] = { 0, 1, UINT64_MAX, UINT64_C(0x5000000000000007) };
    sb_announce_note_t n;
    unsigned i;

    for (i = 0; i < 32u; i++) {
        const sb_announce_note_t in = { .running = (i & 1u) != 0u,
                                        .weak = (i & 2u) != 0u,
                                        .level = (uint8_t)((i >> 2) & 3u),
                                        .msg = i < 16u ? 0u : (UINT64_C(1) << 53) - 1u };

        sb_announce_unpack(sb_announce_pack(&in), &n);
        SB_CHECK_EQ_I(n.running, in.running);
        SB_CHECK_EQ_I(n.weak, in.weak);
        SB_CHECK_EQ_U(n.level, in.level);
        SB_CHECK_EQ_U(n.msg, in.msg);
    }
    for (i = 0; i < sizeof not_a_note / sizeof not_a_note[0]; i++) {
        sb_announce_unpack(not_a_note[i], &n);
        SB_CHECK(!n.running && !n.weak && n.level == 0u && n.msg == 0u);
    }
}

SB_TEST(note_is_there_during_a_sound_only)
{
    fx_t *f = &F;
    sb_announce_note_t n;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    SB_CHECK(f->note_was_there); /* written before the first sample */
    sb_announce_unpack(f->flash, &n);
    SB_CHECK(n.running && n.weak); /* the source is not known yet: weak */
    SB_CHECK_EQ_U(n.msg, 7);
    end(f, true);
    sb_announce_unpack(f->flash, &n);
    SB_CHECK(!n.running);
    /* Repeats and tones load the supply as much. */
    (void)repeat(f);
    SB_CHECK(f->note_was_there);
}

/* A weak charger that dips at every sound: announce, dip, restart, announce. */
SB_TEST(the_endless_loop_ends)
{
    static const sb_announce_limits_t want[] = { SB_ANNOUNCE_NORMAL, SB_ANNOUNCE_CAREFUL,
                                                 SB_ANNOUNCE_LOWEST };
    fx_t *f = &F;
    uint64_t flash = 0;
    unsigned i;

    for (i = 0; i < 3u; i++) {
        /* The chip reports "power on" for it (finding 4). */
        SB_CHECK_EQ_I(start(f, flash, 0, SB_LINK_RESET_POWERON), i > 0u);
        message(f, 7);
        SB_CHECK(f->playing);
        SB_CHECK_EQ_I(f->limits, want[i]);
        flash = f->flash; /* the power goes now */
    }
    /* The fourth start makes no sound: the screen has it, until a key. */
    SB_CHECK(start(f, flash, 0, SB_LINK_RESET_POWERON));
    SB_CHECK(sb_announce_silent(&f->a));
    message(f, 7);
    message(f, 8);
    (void)repeat(f);
    SB_CHECK_EQ_U(f->plays, 0);
    SB_CHECK_EQ_U(f->unheard_n, 2);
    SB_CHECK_EQ_U(f->handled_n, 0);
    /* It stays like that over a restart for another reason. */
    SB_CHECK(!start(f, f->flash, 0, SB_LINK_RESET_SOFTWARE));
    SB_CHECK(sb_announce_silent(&f->a));

    /* The key: the next sound is tried at the lowest level again. */
    sb_announce_confirmed(&f->a);
    SB_CHECK(!sb_announce_silent(&f->a));
    message(f, 9);
    SB_CHECK(f->playing);
    SB_CHECK_EQ_I(f->limits, SB_ANNOUNCE_LOWEST);
    end(f, true);
    /* That works: a weak source keeps the level. */
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_LOWEST);
    SB_CHECK(!start(f, f->flash, 9, SB_LINK_RESET_SOFTWARE));
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_LOWEST);
    /* Switched on without a note: another charger, perhaps. */
    SB_CHECK(!start(f, f->flash, 9, SB_LINK_RESET_POWERON));
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_NORMAL);
}

SB_TEST(a_strong_source_ends_the_trouble)
{
    fx_t *f = &F;
    uint64_t flash;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    flash = f->flash;
    SB_CHECK(start(f, flash, 0, SB_LINK_RESET_POWERON));
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_CAREFUL);
    /* The trouble was with a weak source, and this one is strong. */
    sb_announce_weak(&f->a, false);
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_NORMAL);
    SB_CHECK_EQ_U(level_in_flash(f), 0);

    /* Trouble on a strong source is not low voltage by itself, but the level
     * rises all the same; a sound that is heard brings it back. */
    message(f, 8);
    flash = f->flash;
    SB_CHECK(!start(f, flash, 0, SB_LINK_RESET_POWERON));
    sb_announce_weak(&f->a, false);
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_CAREFUL);
    message(f, 8);
    end(f, true);
    SB_CHECK_EQ_I(sb_announce_limits(&f->a), SB_ANNOUNCE_NORMAL);

    /* The source changes during the sound: the note follows. */
    message(f, 9);
    sb_announce_weak(&f->a, true);
    SB_CHECK(start(f, f->flash, 8, SB_LINK_RESET_POWERON));
}

SB_TEST(a_cut_after_the_sound_does_not_count)
{
    fx_t *f = &F;
    uint64_t during;

    /* The number is stored, the note is not taken back yet: the power goes. */
    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    during = f->flash;
    SB_CHECK(!start(f, during, 7, SB_LINK_RESET_POWERON));
    SB_CHECK_EQ_U(f->a.note.level, 0);
    /* A crash during a sound: careful, but the supply is not blamed. */
    SB_CHECK(!start(f, during, 6, SB_LINK_RESET_PANIC));
    SB_CHECK_EQ_U(f->a.note.level, 1);
    /* Counted once: the next start finds no note. */
    SB_CHECK(!start(f, f->flash, 6, SB_LINK_RESET_PANIC));
    SB_CHECK_EQ_U(f->a.note.level, 1);
}

SB_TEST(a_planned_restart_leaves_no_note)
{
    fx_t *f = &F;

    (void)start(f, 0, 0, SB_LINK_RESET_POWERON);
    message(f, 7);
    message(f, 8);
    SB_CHECK(sb_announce_busy(&f->a));
    sb_announce_stop(&f->a);
    SB_CHECK(!sb_announce_busy(&f->a));
    f->playing = false;
    sb_announce_done(&f->a, false, f->now); /* what the speaker says about it */
    later(f, 60000);
    SB_CHECK_EQ_U(f->plays, 1);
    SB_CHECK_EQ_U(f->handled_n, 0); /* the server sends both again */
    SB_CHECK_EQ_U(f->unheard_n, 0);
    SB_CHECK(!start(f, f->flash, 0, SB_LINK_RESET_SOFTWARE));
    SB_CHECK_EQ_U(f->a.note.level, 0);
}

/* ---- finding 2: a repeat never sounds like a payment ------------------- */

static unsigned tone_of(sb_sale_say_t kind, bool again, bool test, sb_sound_t *s)
{
    sb_announce_sound_t in;

    memset(&in, 0, sizeof in);
    in.what.kind = kind;
    in.what.amount = 15000;
    in.what.voice = true;
    in.what.speak_amount = kind != SB_SALE_SAY_ALERT_ORPHAN;
    in.what.repeat = again;
    in.what.test = test;
    return sb_announce_compose(s, &in, NULL);
}

SB_TEST(a_repeat_and_a_test_have_another_tone)
{
    sb_sound_t real, late, repeated, repeated_late, tested, notice;

    SB_CHECK_EQ_U(tone_of(SB_SALE_SAY_PAYMENT, false, false, &real), 0);
    (void)tone_of(SB_SALE_SAY_LATE_PAYMENT, false, false, &late);
    (void)tone_of(SB_SALE_SAY_PAYMENT, true, false, &repeated);
    (void)tone_of(SB_SALE_SAY_LATE_PAYMENT, true, false, &repeated_late);
    (void)tone_of(SB_SALE_SAY_PAYMENT, false, true, &tested);
    sb_sound_clear(&notice);
    SB_CHECK(sb_sound_add_signal(&notice, SB_SOUND_NOTICE));
    /* Without a voice pack the tone is all there is. */
    SB_CHECK(memcmp(&repeated, &notice, sizeof notice) == 0);
    SB_CHECK(memcmp(&repeated_late, &notice, sizeof notice) == 0);
    SB_CHECK(memcmp(&tested, &notice, sizeof notice) == 0);
    SB_CHECK(memcmp(&real, &notice, sizeof notice) != 0);
    SB_CHECK(memcmp(&late, &notice, sizeof notice) != 0);
}

/* A pack with every clip but one (0: with all). */
static uint8_t pack_bytes[32768];
static uint8_t pcm[SB_VOICE_CLIP_COUNT][4];

static bool pack_without(sb_voicepack_t *pack, sb_clip_id_t missing)
{
    static vtp_clip_t clips[SB_VOICE_CLIP_COUNT];
    uint32_t n = 0;
    size_t i;
    size_t total;

    for (i = 0; i < SB_VOICE_CLIP_COUNT; i++) {
        if (sb_voice_clips[i].id != missing) {
            clips[n++] = (vtp_clip_t){ sb_voice_clips[i].id, pcm[i], sizeof pcm[i] };
        }
    }
    total = vtp_build(pack_bytes, sizeof pack_bytes, clips, n, "", 0, 1);
    return total > 0u && sb_voicepack_open(pack, pack_bytes, total, vtp_sha, NULL) ==
                             SB_VOICEPACK_OK;
}

static unsigned words(const sb_voicepack_t *pack, bool again, bool test, sb_lang_mode_t lang,
                      sb_sound_t *s)
{
    sb_announce_sound_t in;

    memset(&in, 0, sizeof in);
    in.what.kind = SB_SALE_SAY_PAYMENT;
    in.what.amount = 15000;
    in.what.lang = lang;
    in.what.voice = true;
    in.what.speak_amount = true;
    in.what.repeat = again;
    in.what.test = test;
    return sb_announce_compose(s, &in, pack);
}

/* A pack made before these clips existed has all the others. The repeat must
 * not fall back to "Payment received", nor the test payment to a real one. */
SB_TEST(a_missing_mark_leaves_the_tone_alone)
{
    static const struct {
        sb_lang_mode_t lang;
        sb_clip_id_t last;
        sb_clip_id_t test;
    } k[] = { { SB_LANG_MODE_EN, SB_CLIP_EN_LAST_PAYMENT, SB_CLIP_EN_TEST },
              { SB_LANG_MODE_HI, SB_CLIP_HI_LAST_PAYMENT, SB_CLIP_HI_TEST },
              { SB_LANG_MODE_EN_HI, SB_CLIP_HI_LAST_PAYMENT, SB_CLIP_EN_TEST } };
    sb_voicepack_t pack;
    sb_sound_t s;
    sb_sound_t notice;
    size_t i;

    sb_sound_clear(&notice);
    SB_CHECK(sb_sound_add_signal(&notice, SB_SOUND_NOTICE));
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        unsigned real;

        SB_REQUIRE(pack_without(&pack, 0));
        real = words(&pack, false, false, k[i].lang, &s);
        SB_CHECK(real > 1u);
        SB_CHECK(words(&pack, true, false, k[i].lang, &s) > 1u);
        SB_CHECK_EQ_U(words(&pack, false, true, k[i].lang, &s), real + 1u);

        SB_REQUIRE(pack_without(&pack, k[i].last));
        SB_CHECK_EQ_U(words(&pack, true, false, k[i].lang, &s), 0);
        SB_CHECK(memcmp(&s, &notice, sizeof s) == 0);
        SB_CHECK_EQ_U(words(&pack, false, false, k[i].lang, &s), real);

        SB_REQUIRE(pack_without(&pack, k[i].test));
        SB_CHECK_EQ_U(words(&pack, false, true, k[i].lang, &s), 0);
        SB_CHECK(memcmp(&s, &notice, sizeof s) == 0);
        SB_CHECK_EQ_U(words(&pack, false, false, k[i].lang, &s), real);
    }
}

int main(void)
{
    sb_test_begin("announce (order, end and restarts of the sounds)");
    SB_RUN(handled_only_when_the_sound_has_ended);
    SB_RUN(messages_play_in_order);
    SB_RUN(the_list_holds_as_many_as_the_link);
    SB_RUN(cut_short_is_tried_three_times_then_shown);
    SB_RUN(a_dead_speaker_never_blocks_the_shop);
    SB_RUN(nothing_is_said_before_the_settings_are_known);
    SB_RUN(one_repeat_waits_and_a_payment_goes_first);
    SB_RUN(note_packs_and_unpacks);
    SB_RUN(note_is_there_during_a_sound_only);
    SB_RUN(the_endless_loop_ends);
    SB_RUN(a_strong_source_ends_the_trouble);
    SB_RUN(a_cut_after_the_sound_does_not_count);
    SB_RUN(a_planned_restart_leaves_no_note);
    SB_RUN(a_repeat_and_a_test_have_another_tone);
    SB_RUN(a_missing_mark_leaves_the_tone_alone);
    return sb_test_end();
}
