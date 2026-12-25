/* test_chord.c - the factory-reset chord. */
#include "sb_chord.h"
#include "sb_test.h"

/* Both keys down from down_at until up_at; returns the last state and when
 * DONE came (0: never). */
static sb_chord_state_t run(sb_ms_t t0, sb_ms_t down_at, sb_ms_t up_at, sb_ms_t *done_at)
{
    sb_chord_t c;
    sb_ms_t t;

    *done_at = 0;
    sb_chord_init(&c, t0);
    for (t = 0; t < 20000u; t++) {
        bool changed = sb_chord_step(&c, t >= down_at && t < up_at, t0 + t);

        if (changed && c.state == SB_CHORD_DONE) {
            SB_CHECK_EQ_U(*done_at, 0); /* once */
            *done_at = t;
        }
    }
    return c.state;
}

SB_TEST(held_from_power_up_counts)
{
    sb_ms_t done;

    SB_CHECK_EQ_I(run(0, 0, 20000, &done), SB_CHORD_DONE);
    SB_CHECK_EQ_U(done, SB_CHORD_HOLD_MS);
    SB_CHECK_EQ_I(run(123456, SB_CHORD_START_MS, 20000, &done), SB_CHORD_DONE);
    SB_CHECK_EQ_U(done, SB_CHORD_HOLD_MS);
}

SB_TEST(anything_else_does_not)
{
    sb_ms_t done;

    /* never, too late, let go too soon, let go one moment before the end */
    SB_CHECK_EQ_I(run(0, 20000, 20000, &done), SB_CHORD_OFF);
    SB_CHECK_EQ_I(run(0, SB_CHORD_START_MS + 1u, 20000, &done), SB_CHORD_OFF);
    SB_CHECK_EQ_I(run(0, 0, SB_CHORD_START_MS, &done), SB_CHORD_OFF);
    SB_CHECK_EQ_I(run(0, 0, SB_CHORD_HOLD_MS, &done), SB_CHORD_OFF);
    SB_CHECK_EQ_U(done, 0);
}

SB_TEST(a_gap_ends_it_for_good)
{
    sb_chord_t c;
    sb_ms_t t;

    sb_chord_init(&c, 0);
    for (t = 0; t < 20000u; t++) {
        (void)sb_chord_step(&c, t != 4000u, t);
        SB_CHECK(c.state != SB_CHORD_DONE);
    }
    SB_CHECK_EQ_I(c.state, SB_CHORD_OFF);
}

int main(void)
{
    sb_test_begin("chord");
    SB_RUN(held_from_power_up_counts);
    SB_RUN(anything_else_does_not);
    SB_RUN(a_gap_ends_it_for_good);
    return sb_test_end();
}
