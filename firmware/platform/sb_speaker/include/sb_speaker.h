/*
 * sb_speaker.h - plays one sound at a time and says how it ended.
 *
 * One task owns the I2S bus and the amplifier's SD_MODE pin. Which sound comes
 * next, and what follows from its end, is decided by the announce component.
 * A payment is announced even when the voice pack is missing or damaged: with
 * its tone (architecture 6.4).
 */
#ifndef SB_SPEAKER_H
#define SB_SPEAKER_H

#include "sb_announce.h"

typedef enum {
    SB_SPEAKER_IDLE = 0,
    SB_SPEAKER_BUSY,
    SB_SPEAKER_HEARD, /* every sample went to the amplifier */
    SB_SPEAKER_FAILED /* it was cut short */
} sb_speaker_state_t;

/* First thing at start-up: hold the amplifier off. */
void sb_speaker_mute_pin(void);

/* Check the voice packs (about a second), start the bus and the task. When it
 * returns false, sb_speaker_play tries the bus again each time. */
bool sb_speaker_init(void);

/* Start this sound; most_pct limits it further than sb_speaker_cap. False when
 * the speaker did not start, or still plays. */
bool sb_speaker_play(const sb_announce_sound_t *sound, uint8_t most_pct);
/* How is it going? HEARD and FAILED are given once, then it is IDLE. A state,
 * not an event: it cannot be lost. */
sb_speaker_state_t sb_speaker_result(void);

/* The volume wanted, from the next sound on. In percent of the ceiling. */
void sb_speaker_volume(uint8_t pct);
/* The most the USB source allows. A lower one acts at once: the amplifier goes
 * off, and the sound starts again from the beginning at the lower level. */
void sb_speaker_cap(uint8_t pct);

/* Stop at once and stay silent until the next restart; returns when the
 * amplifier is off. For eFuse writes (board rule F4) and planned restarts. */
bool sb_speaker_quiet(void);

/* The version of the voice pack in use; "none" without one. */
const char *sb_speaker_voice(void);

#endif /* SB_SPEAKER_H */
