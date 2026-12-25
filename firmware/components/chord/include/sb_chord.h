/*
 * sb_chord.h - two keys held together from power-up (board rule F13, factory
 * reset).
 *
 * Both keys must be down SB_CHORD_START_MS after the start and must stay down,
 * without a gap, until SB_CHORD_HOLD_MS after it. Keys pressed later never
 * count: in a working day nobody can do this by accident.
 */
#ifndef SB_CHORD_H
#define SB_CHORD_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_CHORD_START_MS 1500u
#define SB_CHORD_HOLD_MS 8000u /* before a held key counts as stuck (10 s) */

typedef enum {
    SB_CHORD_WAITING = 0, /* too early to tell */
    SB_CHORD_HELD,        /* both down: tell the user what is about to happen */
    SB_CHORD_DONE,        /* held long enough: do it */
    SB_CHORD_OFF          /* not held, or let go. Stays so until a restart. */
} sb_chord_state_t;

typedef struct {
    sb_chord_state_t state;
    sb_ms_t start;
} sb_chord_t;

void sb_chord_init(sb_chord_t *c, sb_ms_t now);

/* Call it often. True when the state changed. */
bool sb_chord_step(sb_chord_t *c, bool both_down, sb_ms_t now);

#ifdef __cplusplus
}
#endif

#endif /* SB_CHORD_H */
