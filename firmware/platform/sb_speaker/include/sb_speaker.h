/*
 * sb_speaker.h - announcements and tones.
 *
 * One task owns the I2S bus and the amplifier's SD_MODE pin. Requests are
 * queued and played one after another, so two payments in a row are both
 * heard. A payment is announced even when the voice pack is missing or
 * damaged: with its tone (architecture 6.4).
 */
#ifndef SB_SPEAKER_H
#define SB_SPEAKER_H

#include "sb_sale.h"
#include "sb_sound.h"

/* First thing at start-up: hold the amplifier off. */
void sb_speaker_mute_pin(void);

/* Check the voice packs (about a second), start the bus and the task. */
bool sb_speaker_init(void);

/* Say or beep this. False when the queue is full (it holds 12). */
bool sb_speaker_announce(const sb_sale_announce_t *what);
/* A signal alone. */
bool sb_speaker_signal(sb_sound_signal_t signal);

/* The volume wanted, and the most the USB source allows; both in percent of
 * full amplitude. They act at once, also in the middle of a sound. Any task. */
void sb_speaker_volume(uint8_t pct);
void sb_speaker_cap(uint8_t pct);

/* Stop at once and stay silent until the next restart; returns when the
 * amplifier is off. For eFuse writes (board rule F4). */
bool sb_speaker_quiet(void);

/* The version of the voice pack in use; "none" without one. */
const char *sb_speaker_voice(void);

#endif /* SB_SPEAKER_H */
