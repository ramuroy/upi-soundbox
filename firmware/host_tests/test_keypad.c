/*
 * test_keypad.c - the keypad scan and debounce logic against a model of the
 * real matrix.
 *
 * The model has 16 switches with no diodes. A read of one row returns every
 * column that is connected to that row through closed switches, by any
 * path, so three closed corners of a rectangle make the fourth read closed
 * exactly as on the board. Each switch can bounce for up to 5 ms after a
 * press and after a release. Model time is in quarter milliseconds so that
 * ticks can jitter and bounce can fall between ticks.
 */
#include "sb_keypad.h"
#include "sb_test.h"

#include <stdlib.h>

#define QPM 4u /* quarter-milliseconds per millisecond */
#define MAX_LOG 8192u

typedef struct {
    bool pressed;        /* where the contact settles */
    uint64_t t_change;   /* model time of the last press or release */
    uint32_t bounce_len; /* quarter-ms of bounce after t_change, <= 20 */
    uint32_t bounce_bits; /* bit i: contact closed during quarter-ms i */
    uint64_t closed_until; /* latest model time the contact may have been closed */
} sw_t;

typedef struct {
    sb_keypad_t kp;
    sw_t sw[16];
    uint64_t tq;  /* model time, quarter-ms */
    uint8_t row;  /* row the "platform" is driving */
    bool drain;   /* pop events into the log after every tick */
    sb_keypad_event_t log[MAX_LOG];
    size_t n_log;
    unsigned long scans;
} sim_t;

static sim_t S; /* one simulator, reused: it is too big for the stack */

static void sim_init(sim_t *s)
{
    memset(s, 0, sizeof *s);
    sb_keypad_init(&s->kp);
    s->row = sb_keypad_first_row(&s->kp);
    s->drain = true;
    s->tq = 1000u * QPM;
}

static void sim_tick(sim_t *s);

/* A keypad that has been scanning for a while with no key down. */
static void sim_begin(sim_t *s)
{
    int i;

    sim_init(s);
    for (i = 0; i < 8; i++) {
        sim_tick(s);
        s->tq += QPM;
    }
}

static bool contact(const sim_t *s, unsigned idx)
{
    const sw_t *w = &s->sw[idx];

    if (s->tq >= w->t_change && s->tq - w->t_change < w->bounce_len) {
        return ((w->bounce_bits >> (unsigned)(s->tq - w->t_change)) & 1u) != 0u;
    }
    return w->pressed;
}

/* What the column pins read while `row` is driven low: bit c = 1 is high. */
static uint8_t read_columns(const sim_t *s, uint8_t row)
{
    unsigned rows = 1u << row;
    unsigned cols = 0;
    bool grew = true;
    unsigned r, c;

    while (grew) {
        grew = false;
        for (r = 0; r < 4; r++) {
            for (c = 0; c < 4; c++) {
                if (!contact(s, r * 4u + c)) {
                    continue;
                }
                if ((rows >> r) & 1u) {
                    if (!((cols >> c) & 1u)) {
                        cols |= 1u << c;
                        grew = true;
                    }
                }
                if ((cols >> c) & 1u) {
                    if (!((rows >> r) & 1u)) {
                        rows |= 1u << r;
                        grew = true;
                    }
                }
            }
        }
    }
    /* The upper four bits are noise that the component must ignore. */
    return (uint8_t)((~cols & 0x0Fu) | 0xA0u);
}

static void sim_drain(sim_t *s)
{
    sb_keypad_event_t ev;

    while (sb_keypad_pop(&s->kp, &ev)) {
        if (s->n_log < MAX_LOG) {
            s->log[s->n_log++] = ev;
        }
    }
}

/* One scan tick at the current model time. */
static void sim_tick(sim_t *s)
{
    uint8_t levels = read_columns(s, s->row);

    s->row = sb_keypad_scan(&s->kp, levels, (sb_ms_t)(s->tq / QPM));
    s->scans++;
    if (s->drain) {
        sim_drain(s);
    }
}

/* Run with ticks exactly 1 ms apart. */
static void sim_run_ms(sim_t *s, unsigned ms)
{
    unsigned i;

    for (i = 0; i < ms; i++) {
        sim_tick(s);
        s->tq += QPM;
    }
}

static void sw_set(sim_t *s, unsigned idx, bool pressed, uint32_t bounce_len, uint32_t bits)
{
    sw_t *w = &s->sw[idx];

    if (bounce_len > 20u) {
        bounce_len = 20u;
    }
    if (w->pressed || pressed) {
        /* It was closed, or may be closed during the bounce to come. */
        w->closed_until = s->tq + bounce_len;
    }
    w->pressed = pressed;
    w->t_change = s->tq;
    w->bounce_len = bounce_len;
    w->bounce_bits = bits;
}

static void sim_press(sim_t *s, unsigned idx)
{
    sw_set(s, idx, true, 0, 0);
}

static void sim_release(sim_t *s, unsigned idx)
{
    sw_set(s, idx, false, 0, 0);
}

/* Spread a 5-bit per-millisecond pattern into quarter-millisecond bits. */
static uint32_t spread_ms_pattern(unsigned pattern5)
{
    uint32_t bits = 0;
    unsigned i;

    for (i = 0; i < 5; i++) {
        if ((pattern5 >> i) & 1u) {
            bits |= (uint32_t)0xFu << (4u * i);
        }
    }
    return bits;
}

static unsigned count_ev(const sim_t *s, sb_keypad_ev_type_t type, sb_key_t key)
{
    unsigned n = 0;
    size_t i;

    for (i = 0; i < s->n_log; i++) {
        if (s->log[i].type == type && (key == SB_KEY_NONE || s->log[i].key == key)) {
            n++;
        }
    }
    return n;
}

static sb_key_t key_at(unsigned idx)
{
    return sb_keypad_key_at((uint8_t)(idx / 4u), (uint8_t)(idx % 4u));
}

/*
 * Check that an event stream is well formed. Per key:
 *   up --PRESS--> down --REPEAT*--> --RELEASE--> up
 *   down --STUCK--> stuck --STUCK_CLEARED--> up
 *   up --STUCK--> stuck          (a key that was ignored while closed)
 * OVERFLOW puts every key back to up. Returns the number of violations.
 */
static unsigned stream_violations(const sb_keypad_event_t *ev, size_t n)
{
    enum { K_UP, K_DOWN, K_STUCK } st[SB_KEY_COUNT];
    unsigned bad = 0;
    size_t i;
    unsigned k;

    for (k = 0; k < SB_KEY_COUNT; k++) {
        st[k] = K_UP;
    }
    for (i = 0; i < n; i++) {
        sb_key_t key = ev[i].key;

        if (ev[i].type == SB_KEYPAD_EV_OVERFLOW) {
            if (key != SB_KEY_NONE) {
                bad++;
            }
            for (k = 0; k < SB_KEY_COUNT; k++) {
                st[k] = K_UP;
            }
            continue;
        }
        if (key <= SB_KEY_NONE || key >= SB_KEY_COUNT) {
            bad++;
            continue;
        }
        if (i > 0 && ev[i].at < ev[i - 1].at) {
            bad++; /* time stamps never go backwards */
        }
        switch (ev[i].type) {
        case SB_KEYPAD_EV_PRESS:
            bad += st[key] != K_UP;
            st[key] = K_DOWN;
            break;
        case SB_KEYPAD_EV_RELEASE:
            bad += st[key] != K_DOWN;
            st[key] = K_UP;
            break;
        case SB_KEYPAD_EV_REPEAT:
            bad += st[key] != K_DOWN || key != SB_KEY_CLEAR;
            break;
        case SB_KEYPAD_EV_STUCK:
            bad += st[key] == K_STUCK;
            st[key] = K_STUCK;
            break;
        case SB_KEYPAD_EV_STUCK_CLEARED:
            bad += st[key] != K_STUCK;
            st[key] = K_UP;
            break;
        default:
            bad++;
            break;
        }
    }
    return bad;
}

/* ---- tests ---------------------------------------------------------- */

SB_TEST(numbers_guarantee_five_ms_of_bounce)
{
    /* The claims of the header, recomputed here. */
    SB_CHECK_EQ_U(SB_KEYPAD_TICK_MS, 1);
    SB_CHECK_EQ_U(SB_KEYPAD_ROWS * SB_KEYPAD_TICK_MS, 4); /* matrix period */
    SB_CHECK_EQ_U(SB_KEYPAD_BOUNCE_MAX_MS, 5);
    SB_CHECK(SB_KEYPAD_GUARD_MS > SB_KEYPAD_BOUNCE_MAX_MS);
    /* Nominal span from the first sample to the last but one. */
    SB_CHECK_EQ_U((SB_KEYPAD_STABLE_COUNT - 2u) * SB_KEYPAD_ROWS * SB_KEYPAD_TICK_MS, 8);
    /* Nominal span from the first sample to acceptance. */
    SB_CHECK_EQ_U((SB_KEYPAD_STABLE_COUNT - 1u) * SB_KEYPAD_ROWS * SB_KEYPAD_TICK_MS, 12);
}

SB_TEST(key_map_is_the_documented_layout)
{
    static const sb_key_t want[4][4] = {
        { SB_KEY_1, SB_KEY_2, SB_KEY_3, SB_KEY_CLEAR },
        { SB_KEY_4, SB_KEY_5, SB_KEY_6, SB_KEY_CANCEL },
        { SB_KEY_7, SB_KEY_8, SB_KEY_9, SB_KEY_MENU },
        { SB_KEY_DOT, SB_KEY_0, SB_KEY_REPEAT, SB_KEY_ENTER },
    };
    bool seen[SB_KEY_COUNT];
    uint8_t r, c;
    unsigned k;

    memset(seen, 0, sizeof seen);
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) {
            sb_key_t key = sb_keypad_key_at(r, c);
            SB_CHECK_EQ_I(key, want[r][c]);
            SB_CHECK(key > SB_KEY_NONE && key < SB_KEY_COUNT);
            if (key > SB_KEY_NONE && key < SB_KEY_COUNT) {
                SB_CHECK(!seen[key]); /* each key appears once */
                seen[key] = true;
            }
        }
    }
    for (k = SB_KEY_0; k < SB_KEY_COUNT; k++) {
        SB_CHECK(seen[k]); /* all 16 keys are on the matrix */
    }
    SB_CHECK_EQ_I(sb_keypad_key_at(4, 0), SB_KEY_NONE);
    SB_CHECK_EQ_I(sb_keypad_key_at(0, 4), SB_KEY_NONE);
    SB_CHECK_EQ_I(sb_keypad_key_at(255, 255), SB_KEY_NONE);
}

SB_TEST(scan_walks_the_rows_in_order)
{
    sb_keypad_t kp;
    int i;

    sb_keypad_init(&kp);
    SB_CHECK_EQ_U(sb_keypad_first_row(&kp), 0);
    for (i = 0; i < 20; i++) {
        SB_CHECK_EQ_U(sb_keypad_scan(&kp, 0x0F, (sb_ms_t)i), (unsigned)((i + 1) % 4));
    }
    SB_CHECK_EQ_U(sb_keypad_scan(NULL, 0x0F, 0), 0);
    SB_CHECK_EQ_U(sb_keypad_first_row(NULL), 0);
}

SB_TEST(each_key_presses_and_releases_once)
{
    unsigned idx;

    for (idx = 0; idx < 16; idx++) {
        sim_begin(&S);
        sim_run_ms(&S, 50);
        SB_CHECK_EQ_U(S.n_log, 0);
        sim_press(&S, idx);
        sim_run_ms(&S, 100);
        SB_CHECK_EQ_U(S.n_log, 1);
        SB_CHECK_EQ_I(S.log[0].type, SB_KEYPAD_EV_PRESS);
        SB_CHECK_EQ_I(S.log[0].key, key_at(idx));
        SB_CHECK(sb_keypad_is_down(&S.kp, key_at(idx)));
        SB_CHECK_EQ_U(sb_keypad_closed_mask(&S.kp), 1u << idx);
        sim_release(&S, idx);
        sim_run_ms(&S, 100);
        SB_CHECK_EQ_U(S.n_log, 2);
        SB_CHECK_EQ_I(S.log[1].type, SB_KEYPAD_EV_RELEASE);
        SB_CHECK_EQ_I(S.log[1].key, key_at(idx));
        SB_CHECK(!sb_keypad_is_down(&S.kp, key_at(idx)));
        SB_CHECK_EQ_U(sb_keypad_closed_mask(&S.kp), 0);
    }
}

/* Every 5 ms bounce shape on press and on release, at every phase of the
 * scan and every quarter-millisecond offset: one press, one release. */
SB_TEST(every_bounce_shape_up_to_5_ms_gives_one_press_and_one_release)
{
    static const unsigned keys[] = { 0, 5, 11, 15 };
    unsigned ki, pp, rp, phase;
    unsigned long runs = 0;
    unsigned long bad = 0;
    uint64_t worst_press = 0, best_press = UINT64_MAX;

    for (ki = 0; ki < 4; ki++) {
        for (pp = 0; pp < 32; pp++) {
            for (rp = 0; rp < 32; rp += (ki == 0 ? 1u : 5u)) {
                for (phase = 0; phase < 16; phase++) {
                    unsigned idx = keys[ki];
                    uint64_t t_press, t_ev;

                    sim_begin(&S);
                    sim_run_ms(&S, 20);
                    S.tq += phase; /* shift the press against the tick grid */
                    t_press = S.tq;
                    sw_set(&S, idx, true, 20, spread_ms_pattern(pp));
                    sim_run_ms(&S, 100);
                    sw_set(&S, idx, false, 20, spread_ms_pattern(rp));
                    sim_run_ms(&S, 100);
                    runs++;
                    if (S.n_log != 2 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
                        S.log[1].type != SB_KEYPAD_EV_RELEASE ||
                        S.log[0].key != key_at(idx) || S.log[1].key != key_at(idx)) {
                        bad++;
                        continue;
                    }
                    t_ev = S.log[0].at * QPM; /* the event's ms stamp, floored */
                    if (t_ev + QPM - t_press > worst_press) {
                        worst_press = t_ev + QPM - t_press;
                    }
                    if (t_ev + QPM - t_press < best_press) {
                        best_press = t_ev + QPM - t_press;
                    }
                }
            }
        }
    }
    SB_CHECK_EQ_U(bad, 0);
    SB_CHECK_EQ_U(runs, 32u * 32u * 16u + 3u * 32u * 7u * 16u);
    /* Latency from first contact to the press event: 12 ms at best and
     * 5 (bounce) + 4 (next sample) + 12 = 21 ms at worst, with one
     * millisecond of slack for the whole-millisecond time stamp. */
    SB_CHECK(best_press >= 12u * QPM);
    SB_CHECK(worst_press <= 22u * QPM);
}

/* Random bounce at quarter-millisecond resolution with ticks that jitter by
 * up to +/- 1 ms around their place. */
SB_TEST(random_bounce_with_tick_jitter)
{
    unsigned long bad = 0;
    int trial;

    srand(4150u);
    for (trial = 0; trial < 6000; trial++) {
        unsigned idx = (unsigned)rand() % 16u;
        unsigned plen = (unsigned)rand() % 21u;
        unsigned rlen = (unsigned)rand() % 21u;
        uint32_t pbits = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
        uint32_t rbits = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
        uint64_t base;
        uint64_t last = 0;
        int k;

        sim_begin(&S);
        base = S.tq;
        for (k = 0; k < 260; k++) {
            /* Tick k belongs at base + 4k quarter-ms; it lands within 1 ms. */
            uint64_t t = base + 4u * (uint64_t)k + 4u + (uint64_t)(rand() % 9) - 4u;
            if (t < last) {
                t = last;
            }
            last = t;
            S.tq = t;
            if (k == 20) {
                S.tq += (uint64_t)(rand() % 4);
                sw_set(&S, idx, true, plen, pbits);
            }
            if (k == 130) {
                sw_set(&S, idx, false, rlen, rbits);
            }
            sim_tick(&S);
        }
        if (S.n_log != 2 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
            S.log[1].type != SB_KEYPAD_EV_RELEASE || S.log[0].key != key_at(idx) ||
            S.log[1].key != key_at(idx)) {
            bad++;
        }
    }
    SB_CHECK_EQ_U(bad, 0);
}

/* Ticks that stall and then arrive in bursts must not turn bounce into
 * extra presses: the guard works on time stamps, not on tick counts. */
SB_TEST(stalled_and_bursty_ticks_never_double_a_press)
{
    unsigned long bad = 0;
    int trial;

    srand(77u);
    for (trial = 0; trial < 3000; trial++) {
        unsigned idx = (unsigned)rand() % 16u;
        uint32_t pbits = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
        uint32_t rbits = ((uint32_t)rand() << 16) ^ (uint32_t)rand();
        uint64_t t_end;

        sim_begin(&S);
        sim_run_ms(&S, 10);
        sw_set(&S, idx, true, 20, pbits);
        t_end = S.tq + 400u * QPM;
        while (S.tq < t_end) {
            sim_tick(&S);
            /* gap: often zero (a burst), sometimes up to 8 ms (a stall) */
            S.tq += (rand() % 3 == 0) ? (uint64_t)(rand() % 33) : (uint64_t)(rand() % 2);
        }
        sw_set(&S, idx, false, 20, rbits);
        t_end = S.tq + 400u * QPM;
        while (S.tq < t_end) {
            sim_tick(&S);
            S.tq += (rand() % 3 == 0) ? (uint64_t)(rand() % 33) : (uint64_t)(rand() % 2);
        }
        if (S.n_log != 2 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
            S.log[1].type != SB_KEYPAD_EV_RELEASE) {
            bad++;
        }
    }
    SB_CHECK_EQ_U(bad, 0);
}

/* Many scans at one and the same time stamp, on a contact that is closed:
 * the count alone must not be enough. */
SB_TEST(scans_without_time_passing_do_not_accept_a_key)
{
    int i;

    sim_begin(&S);
    sim_run_ms(&S, 10);
    sim_press(&S, 6);
    for (i = 0; i < 400; i++) {
        sim_tick(&S); /* model time does not advance */
    }
    SB_CHECK_EQ_U(S.n_log, 0);
    sim_run_ms(&S, 30);
    SB_CHECK_EQ_U(S.n_log, 1);
    SB_CHECK_EQ_I(S.log[0].type, SB_KEYPAD_EV_PRESS);
}

SB_TEST(clock_going_backwards_is_held)
{
    sb_keypad_t kp;
    sb_keypad_event_t ev;
    int i;

    sb_keypad_init(&kp);
    for (i = 0; i < 8; i++) {
        sb_keypad_scan(&kp, 0x0F, 1000u + (sb_ms_t)i);
    }
    /* Row 0 reads column 0 low from now on, but the clock jumps back. */
    for (i = 0; i < 400; i++) {
        sb_keypad_scan(&kp, (i % 4 == 0) ? 0x0E : 0x0F, 5u);
    }
    SB_CHECK(!sb_keypad_pop(&kp, &ev)); /* no time has passed: nothing */
    for (i = 0; i < 40; i++) {
        sb_keypad_scan(&kp, (i % 4 == 0) ? 0x0E : 0x0F, 1008u + (sb_ms_t)i);
    }
    SB_CHECK(sb_keypad_pop(&kp, &ev));
    SB_CHECK_EQ_I(ev.type, SB_KEYPAD_EV_PRESS);
    SB_CHECK_EQ_I(ev.key, SB_KEY_1);
    SB_CHECK(ev.at >= 1008u);
}

/* The acceptance rule itself, with hand-made time stamps and no model:
 * four scans of the row in a row, and the last but one at least 6 ms after
 * the first. Key "1" is row 0, column 0. */
static bool press_after_scans_at(const sb_ms_t *times, size_t n)
{
    sb_keypad_t kp;
    sb_keypad_event_t ev;
    size_t i;
    int r;

    sb_keypad_init(&kp);
    for (r = 0; r < 8; r++) {
        (void)sb_keypad_scan(&kp, 0x0F, 100u + (sb_ms_t)r); /* two idle rounds */
    }
    for (i = 0; i < n; i++) {
        (void)sb_keypad_scan(&kp, 0x0E, 1000u + times[i]); /* row 0: column 0 low */
        for (r = 1; r < 4; r++) {
            (void)sb_keypad_scan(&kp, 0x0F, 1000u + times[i]); /* rows 1..3: idle */
        }
    }
    return sb_keypad_pop(&kp, &ev) && ev.type == SB_KEYPAD_EV_PRESS && ev.key == SB_KEY_1;
}

SB_TEST(acceptance_rule_is_four_scans_and_six_ms)
{
    static const sb_ms_t nominal[] = { 0, 4, 8, 12 };
    static const sb_ms_t three[] = { 0, 4, 8 };
    static const sb_ms_t three_spread[] = { 0, 7, 14 };
    static const sb_ms_t four_spread[] = { 0, 7, 14, 15 };
    static const sb_ms_t guard_5[] = { 0, 2, 5, 7 };
    static const sb_ms_t guard_6[] = { 0, 2, 6, 7 };
    static const sb_ms_t guard_5_then_more[] = { 0, 2, 5, 7, 9 };
    static const sb_ms_t burst[] = { 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 5 };
    static const sb_ms_t burst_then_time[] = { 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 6 };

    SB_CHECK(press_after_scans_at(nominal, 4));
    SB_CHECK(!press_after_scans_at(three, 3));
    /* Three scans are not enough even when they are far apart. */
    SB_CHECK(!press_after_scans_at(three_spread, 3));
    SB_CHECK(press_after_scans_at(four_spread, 4));
    /* Four scans are not enough when the third is only 5 ms after the first. */
    SB_CHECK(!press_after_scans_at(guard_5, 4));
    SB_CHECK(press_after_scans_at(guard_6, 4));
    SB_CHECK(press_after_scans_at(guard_5_then_more, 5));
    /* Any number of scans inside 5 ms is not enough. */
    SB_CHECK(!press_after_scans_at(burst, 11));
    SB_CHECK(press_after_scans_at(burst_then_time, 12));
}

/* A closure shorter than 12 ms can be seen by at most three scans of its
 * row, so it produces nothing. From 17 ms up it always registers. */
SB_TEST(short_glitch_produces_nothing)
{
    unsigned d, phase, idx;

    for (idx = 0; idx < 16; idx += 5) {
        for (d = 1; d <= 12; d++) {
            for (phase = 0; phase < 16; phase++) {
                sim_begin(&S);
                sim_run_ms(&S, 20);
                S.tq += phase;
                sim_press(&S, idx);
                S.tq -= phase;
                {
                    /* run d ms of ticks, then release at press time + d ms */
                    unsigned i;
                    for (i = 0; i < d; i++) {
                        sim_tick(&S);
                        S.tq += QPM;
                    }
                    S.tq += phase;
                    sim_release(&S, idx);
                    S.tq -= phase;
                }
                sim_run_ms(&S, 60);
                if (S.n_log != 0) {
                    SB_CHECK_EQ_U(S.n_log, 0);
                    SB_CHECK_EQ_U(d, 0);
                    return;
                }
            }
        }
        for (d = 17; d <= 40; d++) {
            for (phase = 0; phase < 16; phase++) {
                sim_begin(&S);
                sim_run_ms(&S, 20);
                S.tq += phase;
                sim_press(&S, idx);
                sim_run_ms(&S, d);
                sim_release(&S, idx);
                sim_run_ms(&S, 60);
                if (S.n_log != 2 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
                    S.log[1].type != SB_KEYPAD_EV_RELEASE) {
                    SB_CHECK_EQ_U(S.n_log, 2);
                    SB_CHECK_EQ_U(d, 0);
                    return;
                }
            }
        }
    }
    SB_CHECK(1);
}

/* Noise: a contact that flickers closed for one scan now and then. */
SB_TEST(isolated_noise_samples_produce_nothing)
{
    int i;

    sim_begin(&S);
    for (i = 0; i < 2000; i++) {
        if (i % 9 == 0) {
            sim_press(&S, (unsigned)(i / 9) % 16u);
        }
        sim_tick(&S);
        S.tq += QPM;
        if (i % 9 == 2) {
            sim_release(&S, (unsigned)(i / 9) % 16u);
        }
    }
    SB_CHECK_EQ_U(S.n_log, 0);
}

SB_TEST(two_key_rollover_every_pair)
{
    unsigned a, b;

    for (a = 0; a < 16; a++) {
        for (b = 0; b < 16; b++) {
            if (a == b) {
                continue;
            }
            sim_begin(&S);
            sim_run_ms(&S, 10);
            sim_press(&S, a);
            sim_run_ms(&S, 40);
            sim_press(&S, b);
            sim_run_ms(&S, 40);
            sim_release(&S, a);
            sim_run_ms(&S, 40);
            sim_release(&S, b);
            sim_run_ms(&S, 40);
            if (S.n_log != 4 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
                S.log[0].key != key_at(a) || S.log[1].type != SB_KEYPAD_EV_PRESS ||
                S.log[1].key != key_at(b) || S.log[2].type != SB_KEYPAD_EV_RELEASE ||
                S.log[2].key != key_at(a) || S.log[3].type != SB_KEYPAD_EV_RELEASE ||
                S.log[3].key != key_at(b)) {
                SB_CHECK_EQ_U(S.n_log, 4);
                SB_CHECK_EQ_U(a * 100u + b, 9999);
                return;
            }
        }
    }
    SB_CHECK(1);
}

SB_TEST(two_keys_at_the_same_instant_both_register)
{
    unsigned a, b;

    for (a = 0; a < 16; a++) {
        for (b = a + 1; b < 16; b++) {
            sim_begin(&S);
            sim_run_ms(&S, 10);
            sim_press(&S, a);
            sim_press(&S, b);
            sim_run_ms(&S, 40);
            sim_release(&S, a);
            sim_release(&S, b);
            sim_run_ms(&S, 40);
            if (count_ev(&S, SB_KEYPAD_EV_PRESS, key_at(a)) != 1 ||
                count_ev(&S, SB_KEYPAD_EV_PRESS, key_at(b)) != 1 ||
                count_ev(&S, SB_KEYPAD_EV_RELEASE, key_at(a)) != 1 ||
                count_ev(&S, SB_KEYPAD_EV_RELEASE, key_at(b)) != 1 || S.n_log != 4 ||
                stream_violations(S.log, S.n_log) != 0) {
                SB_CHECK_EQ_U(a * 100u + b, 9999);
                return;
            }
        }
    }
    SB_CHECK(1);
}

/* Three keys that cannot make a rectangle all register. */
SB_TEST(three_keys_without_a_rectangle_all_register)
{
    /* One row. */
    sim_begin(&S);
    sim_press(&S, 4);
    sim_run_ms(&S, 40);
    sim_press(&S, 5);
    sim_run_ms(&S, 40);
    sim_press(&S, 6);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_NONE), 3);
    /* One column. */
    sim_begin(&S);
    sim_press(&S, 1);
    sim_run_ms(&S, 40);
    sim_press(&S, 5);
    sim_run_ms(&S, 40);
    sim_press(&S, 13);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_NONE), 3);
    /* A diagonal: no two share a row or a column. */
    sim_begin(&S);
    sim_press(&S, 0);
    sim_run_ms(&S, 40);
    sim_press(&S, 5);
    sim_run_ms(&S, 40);
    sim_press(&S, 10);
    sim_run_ms(&S, 40);
    sim_press(&S, 15);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_NONE), 4);
    SB_CHECK_EQ_U(stream_violations(S.log, S.n_log), 0);
}

/*
 * Ghosting. All 36 rectangles, each of its 4 corners as the phantom, the
 * three real keys pressed in all 6 orders: the first two register, the
 * third (which completes the rectangle) and the phantom never do.
 */
SB_TEST(ghost_every_rectangle_every_order)
{
    static const unsigned perm[6][3] = {
        { 0, 1, 2 }, { 0, 2, 1 }, { 1, 0, 2 }, { 1, 2, 0 }, { 2, 0, 1 }, { 2, 1, 0 }
    };
    unsigned r1, r2, c1, c2, miss, p, i;
    unsigned long sims = 0;
    unsigned long bad = 0;

    for (r1 = 0; r1 < 4; r1++) {
        for (r2 = r1 + 1; r2 < 4; r2++) {
            for (c1 = 0; c1 < 4; c1++) {
                for (c2 = c1 + 1; c2 < 4; c2++) {
                    unsigned corner[4];

                    corner[0] = r1 * 4 + c1;
                    corner[1] = r1 * 4 + c2;
                    corner[2] = r2 * 4 + c1;
                    corner[3] = r2 * 4 + c2;
                    for (miss = 0; miss < 4; miss++) {
                        unsigned real[3];
                        unsigned n = 0;

                        for (i = 0; i < 4; i++) {
                            if (i != miss) {
                                real[n++] = corner[i];
                            }
                        }
                        for (p = 0; p < 6; p++) {
                            unsigned k1 = real[perm[p][0]];
                            unsigned k2 = real[perm[p][1]];
                            unsigned k3 = real[perm[p][2]];
                            unsigned ph = corner[miss];

                            sim_begin(&S);
                            sim_run_ms(&S, 10 + (r1 + c2 + p) % 4u);
                            sim_press(&S, k1);
                            sim_run_ms(&S, 40);
                            sim_press(&S, k2);
                            sim_run_ms(&S, 40);
                            sim_press(&S, k3);
                            sim_run_ms(&S, 60);
                            /* All four positions read closed on the wire. */
                            if (sb_keypad_closed_mask(&S.kp) !=
                                ((1u << corner[0]) | (1u << corner[1]) | (1u << corner[2]) |
                                 (1u << corner[3]))) {
                                bad++;
                            }
                            sim_release(&S, k3);
                            sim_run_ms(&S, 40);
                            sim_release(&S, k2);
                            sim_run_ms(&S, 40);
                            sim_release(&S, k1);
                            sim_run_ms(&S, 40);
                            sims++;
                            if (count_ev(&S, SB_KEYPAD_EV_NONE + 1, key_at(ph)) != 0 ||
                                count_ev(&S, SB_KEYPAD_EV_PRESS, key_at(k3)) != 0 ||
                                count_ev(&S, SB_KEYPAD_EV_RELEASE, key_at(k3)) != 0 ||
                                count_ev(&S, SB_KEYPAD_EV_RELEASE, key_at(ph)) != 0 ||
                                S.n_log != 4 || S.log[0].type != SB_KEYPAD_EV_PRESS ||
                                S.log[0].key != key_at(k1) ||
                                S.log[1].type != SB_KEYPAD_EV_PRESS ||
                                S.log[1].key != key_at(k2) ||
                                S.log[2].type != SB_KEYPAD_EV_RELEASE ||
                                S.log[2].key != key_at(k2) ||
                                S.log[3].type != SB_KEYPAD_EV_RELEASE ||
                                S.log[3].key != key_at(k1) ||
                                stream_violations(S.log, S.n_log) != 0) {
                                bad++;
                            }
                        }
                    }
                }
            }
        }
    }
    SB_CHECK_EQ_U(sims, 36u * 4u * 6u);
    SB_CHECK_EQ_U(bad, 0);
}

/*
 * Ghosting with everything at its worst: the three real keys go down at
 * random moments close together (or at the same instant), each with random
 * bounce, with jittering ticks. Whatever is reported, the phantom never is.
 */
SB_TEST(ghost_never_reported_with_bounce_and_simultaneous_presses)
{
    unsigned long phantom_presses = 0;
    unsigned long violations = 0;
    unsigned long presses = 0;
    int trial;

    srand(2026u);
    for (trial = 0; trial < 12000; trial++) {
        unsigned r1 = (unsigned)rand() % 4u, r2 = (unsigned)rand() % 4u;
        unsigned c1 = (unsigned)rand() % 4u, c2 = (unsigned)rand() % 4u;
        unsigned corner[4], real[3], ph, miss, n = 0, i;
        unsigned t_on[3];
        uint64_t base, last = 0;
        int k;

        if (r1 == r2 || c1 == c2) {
            continue;
        }
        corner[0] = r1 * 4 + c1;
        corner[1] = r1 * 4 + c2;
        corner[2] = r2 * 4 + c1;
        corner[3] = r2 * 4 + c2;
        miss = (unsigned)rand() % 4u;
        ph = corner[miss];
        for (i = 0; i < 4; i++) {
            if (i != miss) {
                real[n++] = corner[i];
            }
        }
        /* Press times in ticks: often identical, otherwise within 30 ms. */
        t_on[0] = 20;
        t_on[1] = 20 + ((rand() % 2) ? 0u : (unsigned)rand() % 30u);
        t_on[2] = 20 + ((rand() % 2) ? 0u : (unsigned)rand() % 30u);

        sim_begin(&S);
        base = S.tq;
        for (k = 0; k < 300; k++) {
            uint64_t t = base + 4u * (uint64_t)k + 4u + (uint64_t)(rand() % 9) - 4u;
            if (t < last) {
                t = last;
            }
            last = t;
            S.tq = t;
            for (i = 0; i < 3; i++) {
                if ((unsigned)k == t_on[i]) {
                    sw_set(&S, real[i], true, (uint32_t)rand() % 21u,
                           ((uint32_t)rand() << 16) ^ (uint32_t)rand());
                }
                if ((unsigned)k == 150u + 25u * i) {
                    sw_set(&S, real[i], false, (uint32_t)rand() % 21u,
                           ((uint32_t)rand() << 16) ^ (uint32_t)rand());
                }
            }
            sim_tick(&S);
        }
        phantom_presses += count_ev(&S, SB_KEYPAD_EV_PRESS, key_at(ph));
        presses += count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_NONE);
        violations += stream_violations(S.log, S.n_log);
        if (sb_keypad_closed_mask(&S.kp) != 0) {
            violations++; /* everything was released: nothing may stay closed */
        }
    }
    SB_CHECK_EQ_U(phantom_presses, 0);
    SB_CHECK_EQ_U(violations, 0);
    SB_CHECK(presses > 4000); /* real keys did register */
    printf("  ghost: %lu presses of real keys, %lu of the phantom\n", presses, phantom_presses);
}

/* A fifth key pressed while a whole rectangle is closed, outside its rows
 * and columns, still registers: it cannot be a phantom. */
SB_TEST(key_outside_a_closed_rectangle_still_registers)
{
    sim_begin(&S);
    sim_press(&S, 0);
    sim_press(&S, 1);
    sim_press(&S, 4); /* 0, 1, 4 and the phantom 5 */
    sim_run_ms(&S, 60);
    S.n_log = 0;
    sim_press(&S, 15);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, 1);
    SB_CHECK_EQ_I(S.log[0].key, SB_KEY_ENTER);
    /* A key in a row of the rectangle and a free column: its row is busy,
     * its column is not, so it is certain too. */
    sim_press(&S, 2);
    sim_run_ms(&S, 40);
    /* Position 2 shares row 0 with keys 0 and 1, and through them row 1
     * reads column 2 as well: the phantom at position 6 appears. Neither
     * can be told apart, so neither registers. */
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_3), 0);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_6), 0);
}

SB_TEST(blocked_key_stays_ignored_until_released)
{
    /* 0 and 5 held (a diagonal), then 1 completes the rectangle 0,1,4,5. */
    sim_begin(&S);
    sim_press(&S, 0);
    sim_run_ms(&S, 40);
    sim_press(&S, 5);
    sim_run_ms(&S, 40);
    sim_press(&S, 1);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_NONE), 2);
    /* Release 0 and 5: key 1 is now alone, but it was never reported and
     * stays ignored. */
    sim_release(&S, 0);
    sim_release(&S, 5);
    sim_run_ms(&S, 200);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_2), 0);
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_2));
    sim_release(&S, 1);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_RELEASE, SB_KEY_2), 0);
    /* Pressed again on its own, it works. */
    sim_press(&S, 1);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_2), 1);
    SB_CHECK_EQ_U(stream_violations(S.log, S.n_log), 0);
}

SB_TEST(key_held_at_start_up_is_not_a_press)
{
    sim_init(&S);
    sim_press(&S, 15); /* Enter is down before the first scan */
    sim_run_ms(&S, 500);
    SB_CHECK_EQ_U(S.n_log, 0);
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_ENTER));
    /* Other keys work meanwhile. */
    sim_press(&S, 0);
    sim_run_ms(&S, 40);
    sim_release(&S, 0);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, 2);
    /* Still closed after the limit: one stuck fault. */
    sim_run_ms(&S, SB_KEYPAD_STUCK_MS);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_STUCK, SB_KEY_ENTER), 1);
    SB_CHECK(sb_keypad_is_stuck(&S.kp, SB_KEY_ENTER));
    sim_release(&S, 15);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_STUCK_CLEARED, SB_KEY_ENTER), 1);
    sim_press(&S, 15);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_ENTER), 1);
    SB_CHECK_EQ_U(stream_violations(S.log, S.n_log), 0);
}

SB_TEST(stuck_key_faults_once_and_recovers)
{
    sb_ms_t t_press;
    size_t n_before;

    sim_begin(&S);
    sim_run_ms(&S, 10);
    sim_press(&S, 9); /* the key "8" */
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, 1);
    t_press = S.log[0].at;
    /* Just short of the limit: nothing yet. */
    sim_run_ms(&S, SB_KEYPAD_STUCK_MS - 60u);
    SB_CHECK_EQ_U(S.n_log, 1);
    sim_run_ms(&S, 100);
    SB_CHECK_EQ_U(S.n_log, 2);
    SB_CHECK_EQ_I(S.log[1].type, SB_KEYPAD_EV_STUCK);
    SB_CHECK_EQ_I(S.log[1].key, SB_KEY_8);
    /* The fault comes at the limit, within one matrix period. */
    SB_CHECK(S.log[1].at >= t_press + SB_KEYPAD_STUCK_MS);
    SB_CHECK(S.log[1].at < t_press + SB_KEYPAD_STUCK_MS + 4u);
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_8));
    SB_CHECK(sb_keypad_is_stuck(&S.kp, SB_KEY_8));
    /* It is reported once only, however long it stays closed. */
    sim_run_ms(&S, 3u * SB_KEYPAD_STUCK_MS);
    SB_CHECK_EQ_U(S.n_log, 2);

    /* Other keys keep working while it is stuck. */
    n_before = S.n_log;
    sim_press(&S, 2);
    sim_run_ms(&S, 40);
    sim_release(&S, 2);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, n_before + 2);
    SB_CHECK_EQ_I(S.log[n_before].type, SB_KEYPAD_EV_PRESS);
    SB_CHECK_EQ_I(S.log[n_before].key, SB_KEY_3);
    SB_CHECK_EQ_I(S.log[n_before + 1].type, SB_KEYPAD_EV_RELEASE);

    /* Release: no release event (the stuck fault ended the press), one
     * "cleared", and then the key works again. */
    n_before = S.n_log;
    sim_release(&S, 9);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, n_before + 1);
    SB_CHECK_EQ_I(S.log[n_before].type, SB_KEYPAD_EV_STUCK_CLEARED);
    SB_CHECK_EQ_I(S.log[n_before].key, SB_KEY_8);
    SB_CHECK(!sb_keypad_is_stuck(&S.kp, SB_KEY_8));
    sim_press(&S, 9);
    sim_run_ms(&S, 40);
    sim_release(&S, 9);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_8), 2);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_RELEASE, SB_KEY_8), 1);
    SB_CHECK_EQ_U(stream_violations(S.log, S.n_log), 0);
}

/* With one key stuck, a second key works, and a phantom still cannot. */
SB_TEST(stuck_key_does_not_let_a_phantom_through)
{
    sim_begin(&S);
    sim_press(&S, 0);
    sim_run_ms(&S, SB_KEYPAD_STUCK_MS + 100u);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_STUCK, SB_KEY_1), 1);
    S.n_log = 0;
    sim_press(&S, 5); /* diagonal to the stuck key: fine */
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_5), 1);
    sim_press(&S, 1); /* completes 0,1,4,5: phantom at 4 */
    sim_run_ms(&S, 60);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_2), 0);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_PRESS, SB_KEY_4), 0);
    SB_CHECK_EQ_U(S.n_log, 1);
}

SB_TEST(clear_auto_repeats_and_no_other_key_does)
{
    unsigned idx;
    sb_ms_t t_press;
    size_t i;

    sim_begin(&S);
    sim_run_ms(&S, 10);
    sim_press(&S, 3); /* Clear */
    sim_run_ms(&S, 2020);
    sim_release(&S, 3);
    sim_run_ms(&S, 300);
    SB_REQUIRE(S.n_log >= 3);
    SB_CHECK_EQ_I(S.log[0].type, SB_KEYPAD_EV_PRESS);
    SB_CHECK_EQ_I(S.log[0].key, SB_KEY_CLEAR);
    t_press = S.log[0].at;
    /* Held about 2000 ms after the press event: repeats at 500, 625, ...
     * up to 2000, which is 13 of them. */
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR), 13);
    for (i = 1; i + 1 < S.n_log; i++) {
        SB_CHECK_EQ_I(S.log[i].type, SB_KEYPAD_EV_REPEAT);
        SB_CHECK_EQ_I(S.log[i].key, SB_KEY_CLEAR);
        SB_CHECK_EQ_U(S.log[i].at, t_press + SB_KEYPAD_REPEAT_DELAY_MS +
                                       (i - 1) * SB_KEYPAD_REPEAT_PERIOD_MS);
    }
    SB_CHECK_EQ_I(S.log[S.n_log - 1].type, SB_KEYPAD_EV_RELEASE);
    /* Nothing after the release. */
    sim_run_ms(&S, 2000);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_NONE), 13);

    /* A short tap of Clear gives no repeat. */
    sim_begin(&S);
    sim_press(&S, 3);
    sim_run_ms(&S, 400);
    sim_release(&S, 3);
    sim_run_ms(&S, 1000);
    SB_CHECK_EQ_U(S.n_log, 2);

    /* No other key repeats, however long it is held (below the stuck limit). */
    for (idx = 0; idx < 16; idx++) {
        if (idx == 3) {
            continue;
        }
        sim_begin(&S);
        sim_press(&S, idx);
        sim_run_ms(&S, 5000);
        sim_release(&S, idx);
        sim_run_ms(&S, 100);
        SB_CHECK_EQ_U(S.n_log, 2);
        SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_NONE), 0);
    }
}

SB_TEST(clear_repeat_stops_at_the_stuck_limit)
{
    unsigned repeats;

    sim_begin(&S);
    sim_press(&S, 3);
    sim_run_ms(&S, SB_KEYPAD_STUCK_MS + 3000u);
    /* Repeats from 500 ms to just before 10 000 ms: (9999 - 500) / 125 + 1. */
    repeats = count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR);
    SB_CHECK_EQ_U(repeats, (SB_KEYPAD_STUCK_MS - 1u - SB_KEYPAD_REPEAT_DELAY_MS) /
                                   SB_KEYPAD_REPEAT_PERIOD_MS + 1u);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_STUCK, SB_KEY_CLEAR), 1);
    SB_CHECK_EQ_I(S.log[S.n_log - 1].type, SB_KEYPAD_EV_STUCK);
    SB_CHECK_EQ_U(stream_violations(S.log, S.n_log), 0);
}

/* After a stall, repeats do not arrive in a burst. */
SB_TEST(repeat_does_not_burst_after_a_stall)
{
    sim_begin(&S);
    sim_press(&S, 3);
    sim_run_ms(&S, 600);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR), 1);
    S.tq += 2000u * QPM; /* no ticks for two seconds */
    sim_run_ms(&S, 100);
    /* One at once, and the next a full period later: not sixteen. */
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR), 2);
    sim_run_ms(&S, 130);
    SB_CHECK_EQ_U(count_ev(&S, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR), 3);
}

/* The overflow rule: 15 events, then the marker, then nothing until read. */
SB_TEST(queue_overflow_is_marked_and_keys_are_forgotten)
{
    sb_keypad_event_t ev;
    unsigned i;
    unsigned n = 0;

    sim_begin(&S);
    S.drain = false;
    /* Seven full taps of "1" make 14 events; then "2" goes down: 15. */
    for (i = 0; i < 7; i++) {
        sim_press(&S, 0);
        sim_run_ms(&S, 40);
        sim_release(&S, 0);
        sim_run_ms(&S, 40);
    }
    sim_press(&S, 1);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(sb_keypad_dropped(&S.kp), 0);
    SB_CHECK(sb_keypad_is_down(&S.kp, SB_KEY_2));
    /* The next event does not fit: "3" goes down. */
    sim_press(&S, 2);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(sb_keypad_dropped(&S.kp), 1);
    /* Both closed keys are now ignored. */
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_2));
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_3));
    /* More events while full are counted, and no second marker is added. */
    sim_press(&S, 15);
    sim_run_ms(&S, 40);
    sim_release(&S, 15);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(sb_keypad_dropped(&S.kp), 2);

    while (sb_keypad_pop(&S.kp, &ev)) {
        if (n < 14) {
            SB_CHECK_EQ_I(ev.type, (n % 2 == 0) ? SB_KEYPAD_EV_PRESS : SB_KEYPAD_EV_RELEASE);
            SB_CHECK_EQ_I(ev.key, SB_KEY_1);
        } else if (n == 14) {
            SB_CHECK_EQ_I(ev.type, SB_KEYPAD_EV_PRESS);
            SB_CHECK_EQ_I(ev.key, SB_KEY_2);
        } else {
            SB_CHECK_EQ_I(ev.type, SB_KEYPAD_EV_OVERFLOW);
            SB_CHECK_EQ_I(ev.key, SB_KEY_NONE);
        }
        n++;
    }
    SB_CHECK_EQ_U(n, 16);
    SB_CHECK(!sb_keypad_pop(&S.kp, &ev));
    SB_CHECK_EQ_I(ev.type, SB_KEYPAD_EV_NONE);

    /* The keys held through the overflow give no release... */
    S.drain = true;
    sim_release(&S, 1);
    sim_release(&S, 2);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, 0);
    /* ...and everything works again afterwards. */
    sim_press(&S, 1);
    sim_run_ms(&S, 40);
    sim_release(&S, 1);
    sim_run_ms(&S, 40);
    SB_CHECK_EQ_U(S.n_log, 2);
    SB_CHECK_EQ_I(S.log[0].type, SB_KEYPAD_EV_PRESS);
    SB_CHECK_EQ_I(S.log[0].key, SB_KEY_2);
    SB_CHECK_EQ_I(S.log[1].type, SB_KEYPAD_EV_RELEASE);
}

/* A key that stays closed through an overflow is reported stuck later, so
 * the fault is not lost with the dropped events. */
SB_TEST(overflow_then_stuck_is_still_reported)
{
    sb_keypad_event_t ev;
    sb_keypad_ev_type_t last_type = SB_KEYPAD_EV_NONE;
    unsigned n = 0;

    sim_begin(&S);
    S.drain = false;
    sim_press(&S, 3); /* Clear: press + repeats fill the queue */
    sim_run_ms(&S, 4000);
    SB_CHECK(sb_keypad_dropped(&S.kp) >= 1);
    SB_CHECK(!sb_keypad_is_down(&S.kp, SB_KEY_CLEAR));
    while (sb_keypad_pop(&S.kp, &ev)) {
        n++;
        last_type = ev.type;
    }
    SB_CHECK_EQ_U(n, 16);
    SB_CHECK_EQ_I(last_type, SB_KEYPAD_EV_OVERFLOW);
    S.drain = true;
    sim_run_ms(&S, SB_KEYPAD_STUCK_MS + 100u);
    SB_CHECK_EQ_U(S.n_log, 1);
    SB_CHECK_EQ_I(S.log[0].type, SB_KEYPAD_EV_STUCK);
    SB_CHECK_EQ_I(S.log[0].key, SB_KEY_CLEAR);
}

SB_TEST(null_arguments_are_safe)
{
    sb_keypad_t kp;
    sb_keypad_event_t ev;

    sb_keypad_init(NULL);
    sb_keypad_init(&kp);
    SB_CHECK(!sb_keypad_pop(NULL, &ev));
    SB_CHECK(!sb_keypad_pop(&kp, NULL));
    SB_CHECK(!sb_keypad_pop(&kp, &ev));
    SB_CHECK(!sb_keypad_is_down(NULL, SB_KEY_1));
    SB_CHECK(!sb_keypad_is_down(&kp, SB_KEY_NONE));
    SB_CHECK(!sb_keypad_is_down(&kp, SB_KEY_COUNT));
    SB_CHECK(!sb_keypad_is_down(&kp, (sb_key_t)999));
    SB_CHECK(!sb_keypad_is_stuck(NULL, SB_KEY_1));
    SB_CHECK_EQ_U(sb_keypad_closed_mask(NULL), 0);
    SB_CHECK_EQ_U(sb_keypad_dropped(NULL), 0);
}

/*
 * A long random soak: keys go down and up at random with random bounce,
 * several at once, ticks jitter, and the reader sometimes falls behind.
 * Invariants:
 *   - the event stream is well formed (every press ends in one release or
 *     one stuck fault, never two presses of one key in a row, ...);
 *   - a press is only ever reported for a switch that really is, or just
 *     was, closed: never for a position that only read closed through
 *     other keys;
 *   - when everything is released and read out, nothing is left down.
 */
/* How many keys does a finished event stream leave down or stuck? */
static unsigned keys_left_down(const sb_keypad_event_t *ev, size_t n)
{
    bool down[SB_KEY_COUNT];
    unsigned left = 0;
    size_t j;

    memset(down, 0, sizeof down);
    for (j = 0; j < n; j++) {
        if (ev[j].type == SB_KEYPAD_EV_OVERFLOW) {
            memset(down, 0, sizeof down);
        } else if (ev[j].key > SB_KEY_NONE && ev[j].key < SB_KEY_COUNT) {
            if (ev[j].type == SB_KEYPAD_EV_PRESS || ev[j].type == SB_KEYPAD_EV_STUCK) {
                down[ev[j].key] = true;
            } else if (ev[j].type == SB_KEYPAD_EV_RELEASE ||
                       ev[j].type == SB_KEYPAD_EV_STUCK_CLEARED) {
                down[ev[j].key] = false;
            }
        }
    }
    for (j = 0; j < SB_KEY_COUNT; j++) {
        left += down[j];
    }
    return left;
}

SB_TEST(random_soak_keeps_its_invariants)
{
    static sb_keypad_event_t all[60000];  /* reader that keeps up */
    static sb_keypad_event_t slow[60000]; /* reader that falls behind */
    static sb_keypad_t kp2;               /* same inputs, slow reader */
    size_t n_all = 0, n_slow = 0;
    unsigned long phantom = 0;
    unsigned long presses = 0;
    unsigned long overflows = 0;
    uint64_t next_change[16];
    uint64_t last = 0;
    unsigned i;
    long k;

    srand(16u);
    sim_begin(&S);
    S.drain = false;
    sb_keypad_init(&kp2);
    for (i = 0; i < 8; i++) {
        (void)sb_keypad_scan(&kp2, 0x0F, (sb_ms_t)(S.tq / QPM) - 8u + i);
    }
    for (i = 0; i < 16; i++) {
        next_change[i] = S.tq + (uint64_t)(rand() % 4000);
    }
    for (k = 0; k < 1500000; k++) {
        uint64_t t = S.tq + 4u + (uint64_t)(rand() % 3) - 1u;
        sb_keypad_event_t ev;
        uint8_t levels;

        if (t < last) {
            t = last;
        }
        last = t;
        S.tq = t;
        for (i = 0; i < 16; i++) {
            if (S.tq >= next_change[i]) {
                bool down = !S.sw[i].pressed;
                sw_set(&S, i, down, (uint32_t)rand() % 21u,
                       ((uint32_t)rand() << 16) ^ (uint32_t)rand());
                /* Held 20 ms to 1 s (now and then far longer: stuck);
                 * idle 20 ms to about 12 s, so keys overlap often but
                 * single presses are common too. */
                if (down) {
                    next_change[i] = S.tq + ((rand() % 400 == 0)
                                                 ? 50000u
                                                 : 80u + (uint64_t)(rand() % 4000));
                } else {
                    next_change[i] = S.tq + 80u + (uint64_t)(rand() % 48000);
                }
            }
        }
        levels = read_columns(&S, S.row);
        SB_CHECK_EQ_U(sb_keypad_first_row(&kp2), S.row);
        (void)sb_keypad_scan(&kp2, levels, (sb_ms_t)(S.tq / QPM));
        sim_tick(&S);

        /* Reader 1 keeps up: every event is checked against the switches
         * at the moment it was decided. */
        while (sb_keypad_pop(&S.kp, &ev)) {
            if (ev.type == SB_KEYPAD_EV_PRESS) {
                unsigned idx;
                presses++;
                for (idx = 0; idx < 16; idx++) {
                    if (key_at(idx) == ev.key) {
                        break;
                    }
                }
                /* Really closed now, or within the last 30 ms. */
                if (idx >= 16 ||
                    !(S.sw[idx].pressed || S.tq <= S.sw[idx].closed_until + 30u * QPM)) {
                    phantom++;
                }
            }
            SB_CHECK(ev.type != SB_KEYPAD_EV_OVERFLOW); /* it never fell behind */
            if (n_all < sizeof all / sizeof all[0]) {
                all[n_all++] = ev;
            }
        }
        /* Reader 2 sleeps for 3 s out of every 10 s. */
        if (k % 10000 < 7000) {
            while (sb_keypad_pop(&kp2, &ev)) {
                overflows += ev.type == SB_KEYPAD_EV_OVERFLOW;
                if (n_slow < sizeof slow / sizeof slow[0]) {
                    slow[n_slow++] = ev;
                }
            }
        }
    }
    /* Release everything and read out. */
    for (i = 0; i < 16; i++) {
        sim_release(&S, i);
    }
    for (k = 0; k < 200; k++) {
        sb_keypad_event_t ev;
        uint8_t levels = read_columns(&S, S.row);

        (void)sb_keypad_scan(&kp2, levels, (sb_ms_t)(S.tq / QPM));
        sim_tick(&S);
        S.tq += QPM;
        while (sb_keypad_pop(&S.kp, &ev)) {
            if (n_all < sizeof all / sizeof all[0]) {
                all[n_all++] = ev;
            }
        }
        while (sb_keypad_pop(&kp2, &ev)) {
            if (n_slow < sizeof slow / sizeof slow[0]) {
                slow[n_slow++] = ev;
            }
        }
    }
    SB_CHECK(n_all < sizeof all / sizeof all[0]); /* the logs did not fill up */
    SB_CHECK(n_slow < sizeof slow / sizeof slow[0]);
    SB_CHECK_EQ_U(stream_violations(all, n_all), 0);
    SB_CHECK_EQ_U(stream_violations(slow, n_slow), 0);
    SB_CHECK_EQ_U(phantom, 0);
    SB_CHECK(presses > 2500);
    SB_CHECK(overflows > 0); /* the slow reader really did overflow its queue */
    SB_CHECK(sb_keypad_dropped(&kp2) >= overflows);
    SB_CHECK_EQ_U(sb_keypad_dropped(&S.kp), 0);
    SB_CHECK_EQ_U(sb_keypad_closed_mask(&S.kp), 0);
    SB_CHECK_EQ_U(sb_keypad_closed_mask(&kp2), 0);
    for (i = 0; i < 16; i++) {
        SB_CHECK(!sb_keypad_is_down(&S.kp, key_at(i)));
        SB_CHECK(!sb_keypad_is_stuck(&S.kp, key_at(i)));
        SB_CHECK(!sb_keypad_is_down(&kp2, key_at(i)));
        SB_CHECK(!sb_keypad_is_stuck(&kp2, key_at(i)));
    }
    SB_CHECK_EQ_U(keys_left_down(all, n_all), 0);
    SB_CHECK_EQ_U(keys_left_down(slow, n_slow), 0);
    printf("  soak: %lu presses, %zu events (fast reader), %zu events and %lu overflow "
           "markers (slow reader), %lu dropped\n",
           presses, n_all, n_slow, overflows, (unsigned long)sb_keypad_dropped(&kp2));
}

int main(void)
{
    sb_test_begin("keypad");
    SB_RUN(numbers_guarantee_five_ms_of_bounce);
    SB_RUN(key_map_is_the_documented_layout);
    SB_RUN(scan_walks_the_rows_in_order);
    SB_RUN(each_key_presses_and_releases_once);
    SB_RUN(every_bounce_shape_up_to_5_ms_gives_one_press_and_one_release);
    SB_RUN(random_bounce_with_tick_jitter);
    SB_RUN(stalled_and_bursty_ticks_never_double_a_press);
    SB_RUN(scans_without_time_passing_do_not_accept_a_key);
    SB_RUN(clock_going_backwards_is_held);
    SB_RUN(acceptance_rule_is_four_scans_and_six_ms);
    SB_RUN(short_glitch_produces_nothing);
    SB_RUN(isolated_noise_samples_produce_nothing);
    SB_RUN(two_key_rollover_every_pair);
    SB_RUN(two_keys_at_the_same_instant_both_register);
    SB_RUN(three_keys_without_a_rectangle_all_register);
    SB_RUN(ghost_every_rectangle_every_order);
    SB_RUN(ghost_never_reported_with_bounce_and_simultaneous_presses);
    SB_RUN(key_outside_a_closed_rectangle_still_registers);
    SB_RUN(blocked_key_stays_ignored_until_released);
    SB_RUN(key_held_at_start_up_is_not_a_press);
    SB_RUN(stuck_key_faults_once_and_recovers);
    SB_RUN(stuck_key_does_not_let_a_phantom_through);
    SB_RUN(clear_auto_repeats_and_no_other_key_does);
    SB_RUN(clear_repeat_stops_at_the_stuck_limit);
    SB_RUN(repeat_does_not_burst_after_a_stall);
    SB_RUN(queue_overflow_is_marked_and_keys_are_forgotten);
    SB_RUN(overflow_then_stuck_is_still_reported);
    SB_RUN(null_arguments_are_safe);
    SB_RUN(random_soak_keeps_its_invariants);
    return sb_test_end();
}
