/* sb_chord.c - see sb_chord.h. */
#include "sb_chord.h"

void sb_chord_init(sb_chord_t *c, sb_ms_t now)
{
    c->state = SB_CHORD_WAITING;
    c->start = now;
}

bool sb_chord_step(sb_chord_t *c, bool both_down, sb_ms_t now)
{
    sb_chord_state_t before = c->state;
    sb_ms_t age = now > c->start ? now - c->start : 0u;

    if (c->state == SB_CHORD_WAITING && age >= SB_CHORD_START_MS) {
        c->state = both_down ? SB_CHORD_HELD : SB_CHORD_OFF;
    } else if (c->state == SB_CHORD_HELD) {
        if (!both_down) {
            c->state = SB_CHORD_OFF;
        } else if (age >= SB_CHORD_HOLD_MS) {
            c->state = SB_CHORD_DONE;
        }
    }
    return c->state != before;
}
