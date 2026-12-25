/*
 * sb_sound.h - what the speaker plays, as 16 kHz 16-bit mono samples.
 *
 * A sound is a list of parts: tones made in code, recorded clips from the
 * voice pack, and gaps. The caller asks for samples block by block, so that
 * it can stop in the middle (a weak USB source is noticed in 20 ms and must be
 * obeyed at once, decision UP-008).
 *
 * The tones need no voice pack: they still work when the pack is damaged
 * (architecture 6.4).
 *
 * Integer arithmetic only. The output is never above full scale.
 */
#ifndef SB_SOUND_H
#define SB_SOUND_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_SOUND_RATE 16000u
#define SB_SOUND_TONE_PCT 50u     /* tone amplitude before the volume */
#define SB_SOUND_RAMP_SAMPLES 80u /* 5 ms */

/* The longest announcement: 34 clips with 33 gaps, and a signal in front
 * (four tones, four gaps). */
#define SB_SOUND_MAX_PARTS 80u

typedef struct {
    const uint8_t *pcm; /* little-endian samples, or NULL for a tone or a gap */
    uint32_t samples;
    uint16_t hz; /* 0 for a gap */
} sb_sound_part_t;

typedef struct {
    sb_sound_part_t part[SB_SOUND_MAX_PARTS];
    uint8_t count;
    uint8_t now; /* the part being played */
    uint32_t at; /* the next sample in it */
} sb_sound_t;

/* Signals without words. */
typedef enum {
    SB_SOUND_PAID = 0, /* a payment */
    SB_SOUND_LATE,     /* a late payment */
    SB_SOUND_ALERT,    /* something to check */
    SB_SOUND_NOTICE    /* volume test, set-up finished */
} sb_sound_signal_t;

void sb_sound_clear(sb_sound_t *s);

/* Each returns false, and adds nothing, when an argument is not usable or
 * the list is full (a signal may then be added in part). */
bool sb_sound_add_tone(sb_sound_t *s, uint16_t hz, uint16_t ms);
bool sb_sound_add_gap(sb_sound_t *s, uint16_t ms);
/* pcm must stay readable until the sound has finished. */
bool sb_sound_add_clip(sb_sound_t *s, const uint8_t *pcm, uint32_t bytes);
bool sb_sound_add_signal(sb_sound_t *s, sb_sound_signal_t signal);

/* The gain for a volume and the cap of the power policy: the lower wins, and
 * both are percent of the board's ceiling, which is percent of full scale (the
 * amplitude that the speaker and the supply can take). 32768 is full scale. */
int32_t sb_sound_gain_q15(uint8_t volume_pct, uint8_t cap_pct, uint8_t ceiling_pct);

/* Write up to samples samples; returns how many. Fewer than asked means the
 * sound has finished. */
size_t sb_sound_fill(sb_sound_t *s, int16_t *out, size_t samples, int32_t gain_q15);

bool sb_sound_finished(const sb_sound_t *s);

/* From the beginning again. */
void sb_sound_rewind(sb_sound_t *s);

#ifdef __cplusplus
}
#endif

#endif /* SB_SOUND_H */
