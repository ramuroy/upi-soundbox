/*
 * test_power.c - USB-C source classification from the CC pins and the
 * UP-008 limits.
 *
 * The thresholds are written out again here as plain numbers, straight from
 * USB Type-C R2.0 Table 4-36, so a wrong constant in the component cannot
 * hide behind itself.
 */
#include "sb_power.h"
#include "sb_test.h"

#include <stdlib.h>

/* Table 4-36 and the hysteresis points, as literal millivolts. */
static const uint32_t UP[4] = { 220, 675, 1250, 2220 };   /* leave level i upwards at >= */
static const uint32_t DOWN[5] = { 0, 180, 645, 1210, 2180 }; /* leave level i downwards below */

/* The test's own hysteresis, written differently from the component's. */
static int ref_level(int prev, uint32_t mv)
{
    int l = prev;

    for (;;) {
        if (l < 4 && mv >= UP[l]) {
            l++;
        } else if (l > 0 && mv < DOWN[l]) {
            l--;
        } else {
            return l;
        }
    }
}

/* The test's own table of what two pin levels mean. */
static int ref_combine(int l1, int l2)
{
    if (l1 == 4 || l2 == 4) {
        return SB_POWER_NONE;
    }
    if (l1 != 0 && l2 != 0) {
        return SB_POWER_DEFAULT;
    }
    return l1 != 0 ? l1 : l2; /* levels 1..3 are classes 1..3; 0 is none */
}

/* Feed the same reading from t0 for `ms` milliseconds, one sample per
 * period. Returns the time after the last sample. */
static sb_ms_t feed(sb_power_t *p, uint32_t cc1, uint32_t cc2, sb_ms_t t0, unsigned ms,
                    unsigned period)
{
    sb_ms_t t;

    for (t = t0; t < t0 + ms; t += period) {
        (void)sb_power_sample(p, cc1, cc2, t);
    }
    return t;
}

/* A device that has settled on the given readings. Returns the next time. */
static sb_ms_t settled(sb_power_t *p, uint32_t cc1, uint32_t cc2)
{
    sb_power_cfg_t cfg;

    sb_power_cfg_default(&cfg);
    cfg.sample_period_ms = 1;
    SB_CHECK(sb_power_init(p, &cfg));
    return feed(p, cc1, cc2, 1000, 400, 1);
}

SB_TEST(constants_are_table_4_36)
{
    SB_CHECK_EQ_U(SB_POWER_VRA_MAX_MV, 150);
    SB_CHECK_EQ_U(SB_POWER_VRA_THRESHOLD_MV, 200);
    SB_CHECK_EQ_U(SB_POWER_VRD_USB_MIN_MV, 250);
    SB_CHECK_EQ_U(SB_POWER_VRD_USB_MAX_MV, 610);
    SB_CHECK_EQ_U(SB_POWER_VRD_USB_THRESHOLD_MV, 660);
    SB_CHECK_EQ_U(SB_POWER_VRD_1A5_MIN_MV, 700);
    SB_CHECK_EQ_U(SB_POWER_VRD_1A5_MAX_MV, 1160);
    SB_CHECK_EQ_U(SB_POWER_VRD_1A5_THRESHOLD_MV, 1230);
    SB_CHECK_EQ_U(SB_POWER_VRD_3A0_MIN_MV, 1310);
    SB_CHECK_EQ_U(SB_POWER_VRD_3A0_MAX_MV, 2040);
    /* Timing, Tables 4-29 and 4-31. */
    SB_CHECK_EQ_U(SB_POWER_T_RP_VALUE_CHANGE_MIN_MS, 10);
    SB_CHECK_EQ_U(SB_POWER_T_RP_VALUE_CHANGE_MAX_MS, 20);
    SB_CHECK_EQ_U(SB_POWER_T_SINK_ADJ_MAX_MS, 60);
    /* The hysteresis points stay inside the gaps between the bands with
     * 20 mV to spare on each side. */
    SB_CHECK(DOWN[1] >= 150 + 20 && UP[0] + 20 <= 250);
    SB_CHECK(DOWN[2] >= 610 + 20 && UP[1] + 20 <= 700);
    SB_CHECK(DOWN[3] >= 1160 + 20 && UP[2] + 20 <= 1310);
    SB_CHECK(DOWN[4] >= 2040 + 20);
}

SB_TEST(plain_thresholds_to_the_millivolt)
{
    SB_CHECK_EQ_I(sb_power_cc_level_plain(0, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(199, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(200, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(659, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(660, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(1229, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(1230, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(1600, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2040, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2200, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2201, 2200), SB_POWER_CC_OVER);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(3300, 2200), SB_POWER_CC_OVER);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(UINT32_MAX, 2200), SB_POWER_CC_OVER);
    /* A nonsense "over" point is pulled into the allowed range, never below
     * the top of vRd-3.0. */
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2040, 0), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2080, 0), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(2081, 0), SB_POWER_CC_OVER);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(5500, UINT32_MAX), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_plain(5501, UINT32_MAX), SB_POWER_CC_OVER);
}

SB_TEST(hysteresis_edges_to_the_millivolt)
{
    /* Rising. */
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OPEN, 219, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OPEN, 220, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_USB, 674, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_USB, 675, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_1A5, 1249, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_1A5, 1250, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_3A0, 2219, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_3A0, 2220, 2200), SB_POWER_CC_OVER);
    /* Falling. */
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_USB, 180, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_USB, 179, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_1A5, 645, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_1A5, 644, 2200), SB_POWER_CC_USB);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_3A0, 1210, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_3A0, 1209, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OVER, 2180, 2200), SB_POWER_CC_OVER);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OVER, 2179, 2200), SB_POWER_CC_3A0);
    /* Several levels in one step. */
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OPEN, 1700, 2200), SB_POWER_CC_3A0);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OPEN, 5000, 2200), SB_POWER_CC_OVER);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_3A0, 0, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OVER, 0, 2200), SB_POWER_CC_OPEN);
    SB_CHECK_EQ_I(sb_power_cc_level_next(SB_POWER_CC_OVER, 900, 2200), SB_POWER_CC_1A5);
    /* A previous level that does not exist: the plain thresholds are used. */
    SB_CHECK_EQ_I(sb_power_cc_level_next((sb_power_cc_level_t)99, 660, 2200), SB_POWER_CC_1A5);
    SB_CHECK_EQ_I(sb_power_cc_level_next((sb_power_cc_level_t)-1, 659, 2200), SB_POWER_CC_USB);
}

/* Every previous level and every reading from 0 to 3000 mV against the
 * test's own implementation. */
SB_TEST(hysteresis_matches_reference_everywhere)
{
    int prev;
    uint32_t mv;
    unsigned long bad = 0;

    for (prev = 0; prev <= 4; prev++) {
        int last = 0;
        for (mv = 0; mv <= 3000; mv++) {
            int got = (int)sb_power_cc_level_next((sb_power_cc_level_t)prev, mv, 2200);
            bad += got != ref_level(prev, mv);
            bad += got < last; /* a higher reading never gives a lower level */
            last = got;
        }
    }
    SB_CHECK_EQ_U(bad, 0);
}

/* A compliant source, read with up to 10 mV of ADC error, gives the right
 * level whatever the pin's level was before. */
SB_TEST(compliant_ranges_are_never_misread)
{
    static const struct { uint32_t lo, hi; int level; } band[] = {
        { 0, 150 + 10, SB_POWER_CC_OPEN },
        { 250 - 10, 610 + 10, SB_POWER_CC_USB },
        { 700 - 10, 1160 + 10, SB_POWER_CC_1A5 },
        { 1310 - 10, 2040 + 10, SB_POWER_CC_3A0 },
    };
    unsigned b;
    int prev;
    uint32_t mv;
    unsigned long bad = 0;

    for (b = 0; b < 4; b++) {
        for (prev = 0; prev <= 4; prev++) {
            for (mv = band[b].lo; mv <= band[b].hi; mv++) {
                bad += (int)sb_power_cc_level_next((sb_power_cc_level_t)prev, mv, 2200) !=
                       band[b].level;
            }
        }
        for (mv = band[b].lo; mv <= band[b].hi; mv++) {
            bad += (int)sb_power_cc_level_plain(mv, 2200) != band[b].level;
        }
    }
    SB_CHECK_EQ_U(bad, 0);
}

SB_TEST(combine_every_pair_of_levels)
{
    int l1, l2;

    for (l1 = 0; l1 <= 4; l1++) {
        for (l2 = 0; l2 <= 4; l2++) {
            uint8_t active = 9, flags = 9;
            sb_power_class_t c = sb_power_combine((sb_power_cc_level_t)l1,
                                                  (sb_power_cc_level_t)l2, &active, &flags);
            SB_CHECK_EQ_I(c, ref_combine(l1, l2));
            if (l1 == 4 || l2 == 4) {
                SB_CHECK_EQ_U(flags, SB_POWER_FLAG_CC_OVER);
                SB_CHECK_EQ_U(active, 0);
            } else if (l1 != 0 && l2 != 0) {
                SB_CHECK_EQ_U(flags, SB_POWER_FLAG_BOTH_CC);
                SB_CHECK_EQ_U(active, 0);
                SB_CHECK_EQ_I(c, SB_POWER_DEFAULT); /* never more than Default */
            } else {
                SB_CHECK_EQ_U(flags, 0);
                SB_CHECK_EQ_U(active, l1 != 0 ? 1 : (l2 != 0 ? 2 : 0));
            }
            /* The out-pointers are optional. */
            SB_CHECK_EQ_I(sb_power_combine((sb_power_cc_level_t)l1, (sb_power_cc_level_t)l2,
                                           NULL, NULL), c);
        }
    }
    /* Spelled out, the cases that matter. */
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_OPEN, SB_POWER_CC_OPEN, NULL, NULL), SB_POWER_NONE);
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_USB, SB_POWER_CC_OPEN, NULL, NULL),
                  SB_POWER_DEFAULT);
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_OPEN, SB_POWER_CC_1A5, NULL, NULL), SB_POWER_1A5);
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_3A0, SB_POWER_CC_OPEN, NULL, NULL), SB_POWER_3A0);
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_3A0, SB_POWER_CC_3A0, NULL, NULL),
                  SB_POWER_DEFAULT);
    SB_CHECK_EQ_I(sb_power_combine(SB_POWER_CC_3A0, SB_POWER_CC_OVER, NULL, NULL), SB_POWER_NONE);
    /* Levels that do not exist are treated as a fault, not as a source. */
    SB_CHECK_EQ_I(sb_power_combine((sb_power_cc_level_t)7, SB_POWER_CC_3A0, NULL, NULL),
                  SB_POWER_NONE);
}

SB_TEST(starts_limited_and_never_assumes_a_strong_source)
{
    sb_power_t p;
    sb_power_policy_t pol;
    sb_ms_t t;
    int changes = 0;

    SB_CHECK(sb_power_init(&p, NULL));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    sb_power_get_policy(&p, &pol);
    SB_CHECK(pol.limited);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 40);
    SB_CHECK_EQ_U(pol.volume_max_pct, 40);
    SB_CHECK_STR(pol.warning, "Use a 5 V USB-C adapter for full volume");
    SB_CHECK_EQ_U(sb_power_active_cc(&p), 0);

    /* A 3 A source from the very first sample: still limited for 150 ms. */
    for (t = 0; t <= 145; t += 5) {
        changes += sb_power_sample(&p, 1700, 0, t);
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    }
    SB_CHECK_EQ_I(changes, 0);
    SB_CHECK(sb_power_sample(&p, 1700, 0, 150));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK_EQ_U(sb_power_active_cc(&p), 1);
    sb_power_get_policy(&p, &pol);
    SB_CHECK(!pol.limited);
    SB_CHECK(pol.warning == NULL);
    /* No further change is reported while nothing changes. */
    for (t = 155; t < 1000; t += 5) {
        SB_CHECK(!sb_power_sample(&p, 1700, 0, t));
    }
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
}

/* Each class from a clean start, on each pin. */
SB_TEST(each_advertisement_on_each_pin)
{
    static const struct { uint32_t mv; sb_power_class_t cls; } c[] = {
        { 0, SB_POWER_NONE },      { 100, SB_POWER_NONE },   { 250, SB_POWER_DEFAULT },
        { 430, SB_POWER_DEFAULT }, { 610, SB_POWER_DEFAULT }, { 700, SB_POWER_1A5 },
        { 930, SB_POWER_1A5 },     { 1160, SB_POWER_1A5 },   { 1310, SB_POWER_3A0 },
        { 1600, SB_POWER_3A0 },    { 1700, SB_POWER_3A0 },   { 2040, SB_POWER_3A0 },
    };
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        sb_power_t p;

        (void)settled(&p, c[i].mv, 0);
        SB_CHECK_EQ_I(sb_power_class(&p), c[i].cls);
        SB_CHECK_EQ_U(sb_power_active_cc(&p), c[i].cls == SB_POWER_NONE ? 0 : 1);
        SB_CHECK_EQ_U(sb_power_flags(&p), 0);
        (void)settled(&p, 0, c[i].mv);
        SB_CHECK_EQ_I(sb_power_class(&p), c[i].cls);
        SB_CHECK_EQ_U(sb_power_active_cc(&p), c[i].cls == SB_POWER_NONE ? 0 : 2);
        /* The other pin sitting on the Ra of a powered cable (up to 0.15 V)
         * changes nothing. */
        (void)settled(&p, 150, c[i].mv);
        SB_CHECK_EQ_I(sb_power_class(&p), c[i].cls);
    }
}

/* The hardware report's ADC range tops out near 1.6 V: a saturated reading
 * is inside vRd-3.0 and means 3 A. */
SB_TEST(saturated_adc_reads_as_3_amps)
{
    sb_power_t p;

    (void)settled(&p, 1600, 0);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    (void)settled(&p, 0, 1600);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK_EQ_U(sb_power_flags(&p), 0);
}

SB_TEST(reading_above_the_possible_range_is_a_fault_not_3_amps)
{
    sb_power_t p;
    sb_power_policy_t pol;
    sb_ms_t t;

    /* 2200 mV is still accepted; well above it is not. */
    (void)settled(&p, 2200, 0);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    (void)settled(&p, 3300, 0);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK_EQ_U(sb_power_flags(&p), SB_POWER_FLAG_CC_OVER);
    SB_CHECK_EQ_U(sb_power_active_cc(&p), 0);
    sb_power_get_policy(&p, &pol);
    SB_CHECK(pol.limited);
    (void)settled(&p, UINT32_MAX, 0);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    (void)settled(&p, 0, 5000);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK_EQ_U(sb_power_flags(&p), SB_POWER_FLAG_CC_OVER);
    /* A good advertisement on one pin does not rescue a fault on the other. */
    (void)settled(&p, 1700, 3300);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK_EQ_U(sb_power_flags(&p), SB_POWER_FLAG_CC_OVER);
    /* Running on 3 A, then a pin goes out of range: limited within 15 ms. */
    t = settled(&p, 1700, 0);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    t = feed(&p, 1700, 3300, t, 15, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK(sb_power_sample(&p, 1700, 3300, t));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
}

SB_TEST(both_pins_pulled_up_is_never_more_than_default)
{
    sb_power_t p;
    sb_ms_t t;
    static const uint32_t v[] = { 250, 610, 700, 1160, 1310, 2040 };
    size_t i, j;

    for (i = 0; i < 6; i++) {
        for (j = 0; j < 6; j++) {
            (void)settled(&p, v[i], v[j]);
            SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
            SB_CHECK_EQ_U(sb_power_flags(&p), SB_POWER_FLAG_BOTH_CC);
            SB_CHECK_EQ_U(sb_power_active_cc(&p), 0);
        }
    }
    /* On 3 A, then the second pin comes up too: down to Default in 15 ms. */
    t = settled(&p, 1700, 0);
    t = feed(&p, 1700, 1700, t, 15, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK(sb_power_sample(&p, 1700, 1700, t));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
}

/* Going down takes downgrade_ms from the first sample that shows it, to the
 * millisecond. */
SB_TEST(downgrade_time_to_the_millisecond)
{
    static const struct { uint32_t from, to; sb_power_class_t a, b; } c[] = {
        { 1700, 930, SB_POWER_3A0, SB_POWER_1A5 },
        { 1700, 430, SB_POWER_3A0, SB_POWER_DEFAULT },
        { 1700, 0, SB_POWER_3A0, SB_POWER_NONE },
        { 930, 430, SB_POWER_1A5, SB_POWER_DEFAULT },
        { 930, 0, SB_POWER_1A5, SB_POWER_NONE },
        { 430, 0, SB_POWER_DEFAULT, SB_POWER_NONE },
    };
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        sb_power_t p;
        sb_ms_t t0 = settled(&p, c[i].from, 0);
        sb_ms_t t;

        SB_CHECK_EQ_I(sb_power_class(&p), c[i].a);
        for (t = t0; t < t0 + 15; t++) {
            SB_CHECK(!sb_power_sample(&p, c[i].to, 0, t));
            SB_CHECK_EQ_I(sb_power_class(&p), c[i].a);
        }
        SB_CHECK(sb_power_sample(&p, c[i].to, 0, t0 + 15));
        SB_CHECK_EQ_I(sb_power_class(&p), c[i].b);
    }
}

/* Going up takes upgrade_ms from the first sample that shows it. */
SB_TEST(upgrade_time_to_the_millisecond)
{
    static const struct { uint32_t from, to; sb_power_class_t a, b; } c[] = {
        { 0, 430, SB_POWER_NONE, SB_POWER_DEFAULT },
        { 0, 930, SB_POWER_NONE, SB_POWER_1A5 },
        { 0, 1700, SB_POWER_NONE, SB_POWER_3A0 },
        { 430, 930, SB_POWER_DEFAULT, SB_POWER_1A5 },
        { 430, 1700, SB_POWER_DEFAULT, SB_POWER_3A0 },
        { 930, 1700, SB_POWER_1A5, SB_POWER_3A0 },
    };
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        sb_power_t p;
        sb_ms_t t0 = settled(&p, c[i].from, 0);
        sb_ms_t t;

        SB_CHECK_EQ_I(sb_power_class(&p), c[i].a);
        for (t = t0; t < t0 + 150; t++) {
            SB_CHECK(!sb_power_sample(&p, c[i].to, 0, t));
            SB_CHECK_EQ_I(sb_power_class(&p), c[i].a);
        }
        SB_CHECK(sb_power_sample(&p, c[i].to, 0, t0 + 150));
        SB_CHECK_EQ_I(sb_power_class(&p), c[i].b);
    }
}

/* With the default 5 ms sampling a drop is acted on within 20 ms of the
 * moment it happened, whenever it falls between two samples: inside
 * tRpValueChange(max) and 40 ms inside tSinkAdj. */
SB_TEST(drop_is_acted_on_within_20_ms_at_5_ms_sampling)
{
    unsigned phase;

    for (phase = 0; phase < 5; phase++) {
        sb_power_t p;
        sb_ms_t t;
        sb_ms_t t_drop = 2000 + phase; /* the source changes Rp here */
        sb_ms_t t_seen = 0;

        SB_CHECK(sb_power_init(&p, NULL));
        for (t = 1000; t < 3000; t += 5) {
            uint32_t mv = t >= t_drop ? 430u : 1700u;
            if (sb_power_sample(&p, mv, 0, t) && t >= t_drop) {
                t_seen = t;
            }
        }
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
        SB_CHECK(t_seen >= t_drop + SB_POWER_T_RP_VALUE_CHANGE_MIN_MS);
        SB_CHECK(t_seen <= t_drop + SB_POWER_T_RP_VALUE_CHANGE_MAX_MS);
        SB_CHECK(t_seen + SB_POWER_APPLY_BUDGET_MS <= t_drop + SB_POWER_T_SINK_ADJ_MAX_MS);
    }
}

SB_TEST(glitches_shorter_than_the_filter_change_nothing)
{
    sb_power_t p;
    sb_ms_t t;
    unsigned len;

    /* On 3 A: every glitch value, every length up to 14 ms. */
    for (len = 1; len <= 14; len++) {
        static const uint32_t glitch[] = { 0, 100, 430, 930, 1100, 3300 };
        size_t g;
        for (g = 0; g < 6; g++) {
            t = settled(&p, 1700, 0);
            t = feed(&p, glitch[g], 0, t, len, 1);
            SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
            t = feed(&p, 1700, 0, t, 300, 1);
            SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
        }
    }
    /* One millisecond longer and it is taken for real. */
    t = settled(&p, 1700, 0);
    t = feed(&p, 430, 0, t, 16, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    /* ...and the way back up takes the full 150 ms. */
    t = feed(&p, 1700, 0, t, 150, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    (void)feed(&p, 1700, 0, t, 1, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
}

SB_TEST(upward_blip_shorter_than_upgrade_time_never_upgrades)
{
    sb_power_t p;
    sb_ms_t t;
    int rounds;

    t = settled(&p, 430, 0);
    for (rounds = 0; rounds < 20; rounds++) {
        t = feed(&p, 1700, 0, t, 150, 1); /* one sample short of the 150 ms */
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
        t = feed(&p, 430, 0, t, 16, 1); /* 15 ms: long enough to count as gone */
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    }
}

/* A PD-capable charger keeps sending messages to a sink that does not
 * answer. Samples that land on them must not delay the step up. */
SB_TEST(pd_message_glitches_do_not_delay_an_upgrade)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 0, 0);
    sb_ms_t t;
    sb_ms_t t_up = 0;

    for (t = t0; t < t0 + 400; t++) {
        /* 3 A on CC1, with a 3 ms burst every 30 ms that reads as anything. */
        unsigned ph = (unsigned)((t - t0) % 30u);
        uint32_t mv = (ph >= 10 && ph < 13) ? (ph == 11 ? 0u : 560u) : 1700u;
        if (sb_power_sample(&p, mv, 0, t)) {
            SB_CHECK_EQ_U(t_up, 0);
            t_up = t;
        }
    }
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK(t_up >= t0 + 150);
    SB_CHECK(t_up <= t0 + 150 + 3); /* at most the length of one burst late */
}

/* The step up is not taken on a sample that itself shows something else. */
SB_TEST(upgrade_is_not_taken_on_a_disagreeing_sample)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 0, 0);
    sb_ms_t t;

    t = feed(&p, 1700, 0, t0, 150, 1); /* t0 .. t0+149 */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK(!sb_power_sample(&p, 0, 0, t)); /* t0+150, but the pin reads 0 */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK(sb_power_sample(&p, 1700, 0, t + 1));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
}

SB_TEST(a_break_as_long_as_the_filter_restarts_the_upgrade)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 0, 0);
    sb_ms_t t;

    t = feed(&p, 1700, 0, t0, 100, 1);
    t = feed(&p, 0, 0, t, 16, 1); /* gone for long enough to count */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    t0 = t;
    t = feed(&p, 1700, 0, t0, 150, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK(sb_power_sample(&p, 1700, 0, t0 + 150));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
}

/* A reading that sits on a threshold with noise inside the hysteresis band
 * never makes the class flap. */
SB_TEST(no_chatter_on_a_threshold)
{
    static const struct { uint32_t thr, noise, below, above; } c[] = {
        { 200, 19, 0, 430 }, { 660, 14, 430, 930 }, { 1230, 19, 930, 1700 }
    };
    size_t i;
    int side;

    srand(436u);
    for (i = 0; i < 3; i++) {
        for (side = 0; side < 2; side++) {
            sb_power_t p;
            sb_ms_t t = settled(&p, side ? c[i].above : c[i].below, 0);
            sb_power_class_t before = sb_power_class(&p);
            int changes = 0;
            int k;

            for (k = 0; k < 20000; k++) {
                uint32_t mv = c[i].thr - c[i].noise + (uint32_t)rand() % (2u * c[i].noise + 1u);
                changes += sb_power_sample(&p, mv, 0, t++);
            }
            SB_CHECK_EQ_I(changes, 0);
            SB_CHECK_EQ_I(sb_power_class(&p), before);
        }
    }
}

SB_TEST(orientation_follows_the_plug)
{
    sb_power_t p;
    sb_ms_t t = settled(&p, 930, 0);

    SB_CHECK_EQ_U(sb_power_active_cc(&p), 1);
    /* Unplugged (in the model: both pins fall), turned over, plugged in. */
    t = feed(&p, 0, 0, t, 100, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK_EQ_U(sb_power_active_cc(&p), 0);
    t = feed(&p, 0, 930, t, 200, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_1A5);
    SB_CHECK_EQ_U(sb_power_active_cc(&p), 2);
    SB_CHECK_EQ_U(sb_power_flags(&p), 0);
}

SB_TEST(a_gap_in_sampling_restarts_every_timer)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 0, 0);
    sb_ms_t t;

    /* An upgrade 100 ms along, then no samples for a second. */
    t = feed(&p, 1700, 0, t0, 100, 1);
    t += 1000;
    SB_CHECK(!sb_power_sample(&p, 1700, 0, t));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    (void)feed(&p, 1700, 0, t + 1, 149, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    SB_CHECK(sb_power_sample(&p, 1700, 0, t + 150));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);

    /* A drop seen once, then a gap: not applied on the first sample after
     * the gap, applied 15 ms of samples later. */
    t = t + 400;
    (void)feed(&p, 1700, 0, t - 249, 249, 1);
    SB_CHECK(!sb_power_sample(&p, 430, 0, t));
    t += 500;
    SB_CHECK(!sb_power_sample(&p, 430, 0, t));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    (void)feed(&p, 430, 0, t + 1, 14, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    SB_CHECK(sb_power_sample(&p, 430, 0, t + 15));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);

    /* A gap of exactly max_gap_ms is not a gap. */
    t0 = settled(&p, 0, 0);
    SB_CHECK(!sb_power_sample(&p, 1700, 0, t0));
    for (t = t0 + 20; t < t0 + 150; t += 20) {
        SB_CHECK(!sb_power_sample(&p, 1700, 0, t));
    }
    SB_CHECK(sb_power_sample(&p, 1700, 0, t0 + 160));
}

SB_TEST(clock_going_backwards_is_held)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 0, 0);
    int i;

    /* Time runs backwards: no time passes, so nothing is decided. */
    for (i = 0; i < 1000; i++) {
        SB_CHECK(!sb_power_sample(&p, 1700, 0, t0 - (sb_ms_t)i));
    }
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
}

SB_TEST(policy_for_each_class)
{
    sb_power_policy_t pol;
    sb_power_cfg_t cfg;

    sb_power_policy_for(NULL, SB_POWER_NONE, &pol);
    SB_CHECK(pol.limited);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 40);
    SB_CHECK_EQ_U(pol.volume_max_pct, 40);
    SB_CHECK_STR(pol.warning, "Use a 5 V USB-C adapter for full volume");
    SB_CHECK_STR(SB_POWER_WARNING_TEXT, "Use a 5 V USB-C adapter for full volume");

    sb_power_policy_for(NULL, SB_POWER_DEFAULT, &pol);
    SB_CHECK(pol.limited);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 40);
    SB_CHECK_EQ_U(pol.volume_max_pct, 40);
    SB_CHECK_STR(pol.warning, "Use a 5 V USB-C adapter for full volume");

    sb_power_policy_for(NULL, SB_POWER_1A5, &pol);
    SB_CHECK(!pol.limited);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 100);
    SB_CHECK_EQ_U(pol.volume_max_pct, 100);
    SB_CHECK(pol.warning == NULL);

    sb_power_policy_for(NULL, SB_POWER_3A0, &pol);
    SB_CHECK(!pol.limited);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 100);
    SB_CHECK_EQ_U(pol.volume_max_pct, 100);
    SB_CHECK(pol.warning == NULL);

    /* A value that is not a class at all is treated as the weakest. */
    sb_power_policy_for(NULL, (sb_power_class_t)42, &pol);
    SB_CHECK(pol.limited);
    SB_CHECK(pol.warning != NULL);

    /* The caps are configuration. */
    sb_power_cfg_default(&cfg);
    cfg.limited_backlight_pct = 25;
    cfg.limited_volume_pct = 60;
    sb_power_policy_for(&cfg, SB_POWER_DEFAULT, &pol);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 25);
    SB_CHECK_EQ_U(pol.volume_max_pct, 60);
    sb_power_policy_for(&cfg, SB_POWER_3A0, &pol);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 100);
    /* A bad configuration falls back to the defaults. */
    cfg.limited_volume_pct = 101;
    sb_power_policy_for(&cfg, SB_POWER_DEFAULT, &pol);
    SB_CHECK_EQ_U(pol.backlight_max_pct, 40);
    SB_CHECK_EQ_U(pol.volume_max_pct, 40);
    sb_power_policy_for(NULL, SB_POWER_DEFAULT, NULL); /* must not crash */
    sb_power_get_policy(NULL, &pol);
    SB_CHECK(pol.limited);
}

/* The arithmetic behind the paper values of the caps, in microamps. */
SB_TEST(default_caps_fit_the_500_ma_budget_on_paper)
{
    const uint32_t source_ua = 500000;      /* Default USB power */
    const uint32_t rail_ua = 400000;        /* 3.3 V rail seen at 5.0 V in, maximum */
    const uint32_t backlight_full_ua = 95000;
    const uint32_t amp_full_ua = 350000;    /* at full volume, quiescent included */
    const uint32_t amp_idle_ua = 3350;
    const uint32_t bl = SB_POWER_DEFAULT_LIMITED_BACKLIGHT_PCT;
    const uint32_t vol = SB_POWER_DEFAULT_LIMITED_VOLUME_PCT;
    uint32_t backlight_ua = backlight_full_ua * bl / 100u;
    /* Supply current goes with output power: amplitude squared. */
    uint32_t amp_ua = (amp_full_ua - amp_idle_ua) / 100u * vol / 100u * vol + amp_idle_ua;

    SB_CHECK_EQ_U(backlight_ua, 38000);
    SB_CHECK(amp_ua > 58000 && amp_ua < 59500);
    SB_CHECK(rail_ua + backlight_ua + amp_ua <= source_ua);
}

SB_TEST(status_string_and_current_limit)
{
    SB_CHECK_STR(sb_power_status_string(SB_POWER_NONE), "default");
    SB_CHECK_STR(sb_power_status_string(SB_POWER_DEFAULT), "default");
    SB_CHECK_STR(sb_power_status_string(SB_POWER_1A5), "1500");
    SB_CHECK_STR(sb_power_status_string(SB_POWER_3A0), "3000");
    SB_CHECK_STR(sb_power_status_string((sb_power_class_t)77), "default");
    SB_CHECK_EQ_U(sb_power_current_limit_ma(SB_POWER_NONE), 0);
    SB_CHECK_EQ_U(sb_power_current_limit_ma(SB_POWER_DEFAULT), 500);
    SB_CHECK_EQ_U(sb_power_current_limit_ma(SB_POWER_1A5), 1500);
    SB_CHECK_EQ_U(sb_power_current_limit_ma(SB_POWER_3A0), 3000);
    SB_CHECK_EQ_U(sb_power_current_limit_ma((sb_power_class_t)77), 0);
}

SB_TEST(configuration_is_validated)
{
    sb_power_cfg_t d, c;
    sb_power_t p;

    sb_power_cfg_default(&d);
    SB_CHECK(sb_power_cfg_valid(&d));
    SB_CHECK(!sb_power_cfg_valid(NULL));
    SB_CHECK_EQ_U(d.sample_period_ms, 5);
    SB_CHECK_EQ_U(d.upgrade_ms, 150);
    SB_CHECK_EQ_U(d.downgrade_ms, 15);
    SB_CHECK_EQ_U(d.max_gap_ms, 20);
    SB_CHECK_EQ_U(d.over_mv, 2200);

    c = d; c.sample_period_ms = 0;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.downgrade_ms = 9; /* shorter than tRpValueChange */
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.downgrade_ms = 10;
    SB_CHECK(sb_power_cfg_valid(&c));
    c = d; c.downgrade_ms = 35; /* 35 + 5 + 20 = 60: just inside tSinkAdj */
    SB_CHECK(sb_power_cfg_valid(&c));
    c = d; c.downgrade_ms = 36;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.sample_period_ms = 26; c.max_gap_ms = 100; /* 15 + 26 + 20 > 60 */
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.upgrade_ms = 14; /* up must not be faster than down */
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.upgrade_ms = 15;
    SB_CHECK(sb_power_cfg_valid(&c));
    c = d; c.max_gap_ms = 4;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.over_mv = 2079;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.over_mv = 2080;
    SB_CHECK(sb_power_cfg_valid(&c));
    c = d; c.over_mv = 5501;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.limited_backlight_pct = 101;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.limited_volume_pct = 101;
    SB_CHECK(!sb_power_cfg_valid(&c));
    c = d; c.limited_volume_pct = 0; c.limited_backlight_pct = 100;
    SB_CHECK(sb_power_cfg_valid(&c));

    /* A bad configuration: init says so and runs on the defaults. */
    c = d; c.downgrade_ms = 1; c.upgrade_ms = 1;
    SB_CHECK(!sb_power_init(&p, &c));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE);
    (void)feed(&p, 1700, 0, 0, 150, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_NONE); /* the default 150 ms holds */
    SB_CHECK(sb_power_sample(&p, 1700, 0, 150));
    sb_power_cfg_default(NULL); /* must not crash */
}

SB_TEST(null_arguments_are_safe)
{
    SB_CHECK(!sb_power_init(NULL, NULL));
    SB_CHECK(!sb_power_sample(NULL, 1700, 0, 0));
    SB_CHECK_EQ_I(sb_power_class(NULL), SB_POWER_NONE);
    SB_CHECK_EQ_U(sb_power_active_cc(NULL), 0);
    SB_CHECK_EQ_U(sb_power_flags(NULL), 0);
}

/* Readings that keep flipping between two weaker classes must not hold a
 * stronger class up: the level above both is lost as on a clean drop, and
 * the level they flip around is lost soon after. */
SB_TEST(flipping_between_weaker_classes_drops_the_class)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 1700, 0);
    sb_ms_t t;

    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    for (t = t0; t < t0 + 15; t++) {
        (void)sb_power_sample(&p, ((t - t0) % 2u) ? 430u : 930u, 0, t);
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    }
    for (; t < t0 + 200; t++) {
        (void)sb_power_sample(&p, ((t - t0) % 2u) ? 430u : 930u, 0, t);
        SB_CHECK(sb_power_class(&p) < SB_POWER_3A0); /* gone after 15 ms, for good */
    }
    /* Half the time below 1.5 A is far more than a fifth: that level goes too. */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    /* And flipping never climbs: from Default, flipping Default / 3 A. */
    t0 = settled(&p, 430, 0);
    for (t = t0; t < t0 + 5000; t++) {
        (void)sb_power_sample(&p, ((t - t0) % 40u) < 20u ? 430u : 1700u, 0, t);
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    }
}

/* The levels are filtered on separate timers. When a lower level is lost
 * while a higher one has only just been granted, the class must come down
 * and climb again from the start: it must not jump back up. */
SB_TEST(a_lost_lower_level_takes_the_higher_ones_with_it)
{
    sb_power_t p;
    sb_ms_t t0 = settled(&p, 930, 0); /* 1.5 A */
    sb_ms_t t;

    t = feed(&p, 1700, 0, t0, 135, 1);  /* 3 A showing, 135 ms */
    t = feed(&p, 430, 0, t, 14, 1);     /* a break just short of counting */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_1A5);
    t = feed(&p, 1700, 0, t, 2, 1);     /* 3 A again: granted at 150 ms */
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
    /* A second short break. For the 3 A level it is the first since it was
     * granted; for the 1.5 A level it comes on top of the earlier one. */
    t = feed(&p, 430, 0, t, 3, 1);
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    /* 3 A shows again at once, but the class stays down for the full time. */
    t0 = t;
    for (; t < t0 + 150; t++) {
        SB_CHECK(!sb_power_sample(&p, 1700, 0, t));
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
    }
    SB_CHECK(sb_power_sample(&p, 1700, 0, t));
    SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_3A0);
}

/*
 * A long random run against invariants checked from the raw history, with
 * the test's own hysteresis and its own table for the two pins. "Shows k"
 * below means the sample's two pins mean class k or stronger.
 *   up:   the class rises to C only on a sample that shows C, and C has
 *         then been showing for at least upgrade_ms with no unbroken stretch
 *         of downgrade_ms showing less;
 *   down: level k is lost only on a sample that shows less than k, and only
 *         when the samples of the last 5 x downgrade_ms showed less for at
 *         least downgrade_ms in total;
 *   an unbroken downgrade_ms showing less than the class always costs it;
 *   upgrade_ms unbroken showing at least C always gives at least C.
 * So the class never changes before its time has passed and is never
 * stronger than the readings justified.
 */
SB_TEST(random_soak_class_only_changes_as_the_rules_allow)
{
    enum { N = 300000, D = 15, U = 150 };
    static sb_ms_t ts[N];
    static uint8_t cand[N];
    sb_power_t p;
    static const uint32_t centre[5] = { 60, 430, 930, 1700, 3000 };
    int l1 = 0, l2 = 0; /* the test's pin levels */
    int state1 = 0, state2 = 0;
    long hold = 0;
    sb_ms_t t = 5000;
    long i;
    unsigned long ups = 0, downs = 0, live_up = 0, live_down = 0;
    unsigned long bad_flag = 0, bad_up_sample = 0, bad_up_time = 0, bad_down_sample = 0,
                  bad_down_time = 0, bad_live_down = 0, bad_live_up = 0;
    sb_power_class_t prev;

    srand(3610u);
    SB_CHECK(sb_power_init(&p, NULL));
    prev = sb_power_class(&p);
    for (i = 0; i < N; i++) {
        uint32_t v1, v2;
        sb_power_class_t now_cls;
        bool changed;
        long j;

        if (hold-- <= 0) {
            /* A new situation: mostly one pin active, sometimes odd ones. */
            int r = rand() % 100;
            state1 = state2 = 0;
            if (r < 70) {
                if (rand() % 2) {
                    state1 = 1 + rand() % 3;
                } else {
                    state2 = 1 + rand() % 3;
                }
            } else if (r < 80) {
                state1 = 1 + rand() % 3;
                state2 = 1 + rand() % 3;
            } else if (r < 85) {
                state1 = 4;
                state2 = rand() % 4;
            }
            /* Short situations (glitches) and long ones. */
            hold = (rand() % 3 == 0) ? rand() % 6 : rand() % 120;
        }
        v1 = centre[state1] + (uint32_t)(rand() % 41) - 20u;
        v2 = centre[state2] + (uint32_t)(rand() % 41) - 20u;
        if (rand() % 50 == 0) {
            v1 = (uint32_t)rand() % 2500u; /* a stray sample */
        }
        if (rand() % 300 == 0) {
            v1 = 600u + (uint32_t)(i % 120); /* somewhere around a threshold */
        }
        t += 3u + (sb_ms_t)(rand() % 6); /* 3..8 ms: never a gap */

        l1 = (i == 0) ? (int)sb_power_cc_level_plain(v1, 2200) : ref_level(l1, v1);
        l2 = (i == 0) ? (int)sb_power_cc_level_plain(v2, 2200) : ref_level(l2, v2);
        ts[i] = t;
        cand[i] = (uint8_t)ref_combine(l1, l2);

        changed = sb_power_sample(&p, v1, v2, t);
        now_cls = sb_power_class(&p);
        bad_flag += changed != (now_cls != prev);

        if (now_cls > prev) {
            /* Up to C. This sample shows C... */
            uint8_t c = (uint8_t)now_cls;
            long first = i;

            ups++;
            bad_up_sample += cand[i] < c;
            /* ...and walking back over samples that show C, across breaks
             * shorter than D, reaches at least U into the past. */
            j = i;
            while (j >= 0) {
                if (cand[j] >= c) {
                    first = j;
                    j--;
                } else {
                    long run_last = j;
                    while (j > 0 && cand[j - 1] < c) {
                        j--;
                    }
                    if (ts[run_last] - ts[j] >= D) {
                        break; /* a real break: nothing before it counts */
                    }
                    j--;
                }
            }
            bad_up_time += ts[i] - ts[first] < U;
        }
        if (now_cls < prev) {
            /* Down: level k = new class + 1 was lost. This sample shows
             * less than k... */
            uint8_t k = (uint8_t)(now_cls + 1);
            sb_ms_t less = 0;

            downs++;
            bad_down_sample += cand[i] >= k;
            /* ...and the last 5 x D ms showed less than k for at least D
             * in total (each sample stands for the time up to the next). */
            for (j = i - 1; j >= 0 && ts[i] - ts[j] <= 5 * D; j--) {
                if (cand[j] < k) {
                    less += ts[j + 1] - ts[j];
                }
            }
            bad_down_time += less < D;
        }
        if (now_cls > SB_POWER_NONE) {
            /* An unbroken D ms showing less than the class must cost it. */
            j = i;
            while (j > 0 && cand[j] < (uint8_t)now_cls && cand[j - 1] < (uint8_t)now_cls) {
                j--;
            }
            if (cand[i] < (uint8_t)now_cls) {
                live_down++;
                bad_live_down += ts[i] - ts[j] >= D;
            }
        }
        {
            /* U ms unbroken showing at least m gives at least m. */
            uint8_t m = cand[i];
            j = i;
            while (j > 0 && ts[i] - ts[j] < U) {
                j--;
                if (cand[j] < m) {
                    m = cand[j];
                }
            }
            if (ts[i] - ts[j] >= U) {
                live_up++;
                bad_live_up += (uint8_t)now_cls < m;
            }
        }
        prev = now_cls;
    }
    SB_CHECK_EQ_U(bad_flag, 0);
    SB_CHECK_EQ_U(bad_up_sample, 0);
    SB_CHECK_EQ_U(bad_up_time, 0);
    SB_CHECK_EQ_U(bad_down_sample, 0);
    SB_CHECK_EQ_U(bad_down_time, 0);
    SB_CHECK_EQ_U(bad_live_down, 0);
    SB_CHECK_EQ_U(bad_live_up, 0);
    SB_CHECK(ups > 100);
    SB_CHECK(downs > 100);
    SB_CHECK(live_up > 1000);
    SB_CHECK(live_down > 1000);
    printf("  soak: %lu upgrades, %lu downgrades, %lu + %lu liveness checks\n", ups, downs,
           live_up, live_down);
}

SB_TEST(readings_near_the_boards_decision_level_count_as_500_ma)
{
    static const sb_power_class_t from[] = { SB_POWER_DEFAULT, SB_POWER_1A5, SB_POWER_3A0 };
    uint32_t pin;
    size_t i;

    /* The board: half the CC voltage, 328 mV, 15 mV (sb_board.h). */
    for (pin = 0; pin <= 1200u; pin++) {
        uint32_t cc = sb_power_cc_from_sense(pin, 2, 1, 328, 15);

        if (pin <= 343u && 2u * pin > SB_POWER_VRD_USB_MAX_MV) {
            SB_CHECK_EQ_U(cc, SB_POWER_VRD_USB_MAX_MV);
        } else {
            SB_CHECK_EQ_U(cc, 2u * pin); /* also every valid 1.5 A and 3 A level */
        }
    }
    /* From any class, a pin at 343 mV ends limited; 350 mV is a true 1.5 A. */
    for (i = 0; i < sizeof from / sizeof from[0]; i++) {
        sb_power_t p;
        sb_ms_t t;
        uint32_t mv = from[i] == SB_POWER_DEFAULT ? 205u : from[i] == SB_POWER_1A5 ? 465u : 840u;

        SB_CHECK(sb_power_init(&p, NULL));
        for (t = 0; t < 2000u; t += 5u) {
            (void)sb_power_sample(&p, sb_power_cc_from_sense(mv, 2, 1, 328, 15), 0, t);
        }
        SB_CHECK_EQ_I(sb_power_class(&p), from[i]);
        for (; t < 4000u; t += 5u) {
            (void)sb_power_sample(&p, sb_power_cc_from_sense(343, 2, 1, 328, 15), 0, t);
        }
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_DEFAULT);
        for (; t < 6000u; t += 5u) {
            (void)sb_power_sample(&p, sb_power_cc_from_sense(350, 2, 1, 328, 15), 0, t);
        }
        SB_CHECK_EQ_I(sb_power_class(&p), SB_POWER_1A5);
    }
    SB_CHECK_EQ_U(sb_power_cc_from_sense(500, 2, 0, 328, 15), 0);
    SB_CHECK_EQ_U(sb_power_cc_from_sense(UINT32_MAX, 2, 1, 328, 15), UINT32_MAX);
}

int main(void)
{
    sb_test_begin("power");
    SB_RUN(readings_near_the_boards_decision_level_count_as_500_ma);
    SB_RUN(constants_are_table_4_36);
    SB_RUN(plain_thresholds_to_the_millivolt);
    SB_RUN(hysteresis_edges_to_the_millivolt);
    SB_RUN(hysteresis_matches_reference_everywhere);
    SB_RUN(compliant_ranges_are_never_misread);
    SB_RUN(combine_every_pair_of_levels);
    SB_RUN(starts_limited_and_never_assumes_a_strong_source);
    SB_RUN(each_advertisement_on_each_pin);
    SB_RUN(saturated_adc_reads_as_3_amps);
    SB_RUN(reading_above_the_possible_range_is_a_fault_not_3_amps);
    SB_RUN(both_pins_pulled_up_is_never_more_than_default);
    SB_RUN(downgrade_time_to_the_millisecond);
    SB_RUN(upgrade_time_to_the_millisecond);
    SB_RUN(drop_is_acted_on_within_20_ms_at_5_ms_sampling);
    SB_RUN(glitches_shorter_than_the_filter_change_nothing);
    SB_RUN(upward_blip_shorter_than_upgrade_time_never_upgrades);
    SB_RUN(pd_message_glitches_do_not_delay_an_upgrade);
    SB_RUN(upgrade_is_not_taken_on_a_disagreeing_sample);
    SB_RUN(a_break_as_long_as_the_filter_restarts_the_upgrade);
    SB_RUN(no_chatter_on_a_threshold);
    SB_RUN(orientation_follows_the_plug);
    SB_RUN(a_gap_in_sampling_restarts_every_timer);
    SB_RUN(clock_going_backwards_is_held);
    SB_RUN(policy_for_each_class);
    SB_RUN(default_caps_fit_the_500_ma_budget_on_paper);
    SB_RUN(status_string_and_current_limit);
    SB_RUN(configuration_is_validated);
    SB_RUN(null_arguments_are_safe);
    SB_RUN(flipping_between_weaker_classes_drops_the_class);
    SB_RUN(a_lost_lower_level_takes_the_higher_ones_with_it);
    SB_RUN(random_soak_class_only_changes_as_the_rules_allow);
    return sb_test_end();
}
