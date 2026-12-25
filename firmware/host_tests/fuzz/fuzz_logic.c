/*
 * fuzz_logic.c - everything between a finger, a cable or a radio and the
 * sale: the keypad, the amount entry, the USB power classes, the two keys of
 * the factory reset, the pieces of a WebSocket message, the Wi-Fi set-up.
 *
 *   keypad   sixteen contacts that bounce, in a matrix without diodes, seen by
 *            a scan whose ticks come early, late or not at all
 *   amount   any keys against a model that keeps the text as typed
 *   power    any voltages on the two CC pins, at any times
 *   chord    Clear and Enter from power-up
 *   wsmsg    a message cut into frames and pieces, right and wrong
 *   setup    the events of the set-up, wired as in firmware/main/app.c
 *
 * Findings that can be passed over with -k:
 *   slow-upgrade a stronger source is granted after twice the time
 *   setup-stays  the server has answered, but the set-up screen stays
 *   setup-left   the network is stored, but the device never goes back to it
 */
#include "fuzz.h"

#include "sb_amount.h"
#include "sb_chord.h"
#include "sb_keypad.h"
#include "sb_power.h"
#include "sb_setup.h"
#include "sb_wsmsg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ======================================================================= */
/* keypad                                                                  */
/* ======================================================================= */

#define KEYS SB_KEYPAD_KEYS
#define TOUCH_MAX 48u
#define BOUNCE_US (SB_KEYPAD_BOUNCE_MAX_MS * 1000u)
/* Worst case from touching to the event (sb_keypad.h): 21 ms, plus the tick
 * that is late by up to 1 ms, plus the rounding of the time stamp. */
#define PRESS_MAX_US 24000u
/* 12 ms, less the tick that is late, the one that is early, and rounding. */
#define SHORTEST_US 9000u
#define APART_US 60000u

/* One closing of one contact. Times in microseconds. */
typedef struct {
    uint8_t key;
    uint64_t down;  /* first touch */
    uint64_t steady; /* the bounce has ended */
    uint64_t up;    /* starts to open */
    uint64_t open;  /* open for good */
    uint32_t noise; /* which 0.2 ms of the bounces are closed */
    unsigned presses;
    unsigned releases;
    unsigned stucks;
    unsigned cleared;
} touch_t;

/* What a reader of the queue believes. */
typedef struct {
    bool down;
    bool stuck;
    uint64_t since;  /* ms */
    uint64_t repeat; /* ms, 0: none yet */
} belief_t;

typedef struct {
    sb_keypad_t kp;
    touch_t touch[TOUCH_MAX];
    size_t touches;
    belief_t key[KEYS];
    uint64_t last_at;
    unsigned overflows;
    bool physical; /* the contacts are real ones: check against them */
} pad_t;

static pad_t P;

static uint8_t position_of(sb_key_t key)
{
    uint8_t i;

    for (i = 0; i < KEYS; i++) {
        if (sb_keypad_key_at((uint8_t)(i / 4u), (uint8_t)(i % 4u)) == key) {
            return i;
        }
    }
    fz_fail(__FILE__, __LINE__, "key %d is nowhere in the matrix", (int)key);
}

static bool touch_closed(const touch_t *t, uint64_t us)
{
    if (us < t->down || us >= t->open) {
        return false;
    }
    if (us < t->steady) {
        return ((t->noise >> (((us - t->down) / 200u) % 32u)) & 1u) != 0u;
    }
    if (us >= t->up) {
        return ((t->noise >> (31u - ((us - t->up) / 200u) % 32u)) & 1u) != 0u;
    }
    return true;
}

/* The columns that read low when one row is driven: current also finds its
 * way through other closed keys, because there are no diodes. */
static uint8_t columns(uint8_t row, uint64_t us)
{
    uint8_t closed[4] = { 0, 0, 0, 0 };
    uint8_t rows = (uint8_t)(1u << row);
    uint8_t cols = 0;
    unsigned turn, r;
    size_t i;

    for (i = 0; i < P.touches; i++) {
        if (touch_closed(&P.touch[i], us)) {
            unsigned k = P.touch[i].key;

            closed[k / 4u] = (uint8_t)(closed[k / 4u] | (1u << (k % 4u)));
        }
    }
    for (turn = 0; turn < 4u; turn++) {
        for (r = 0; r < 4u; r++) {
            if (((unsigned)rows >> r & 1u) != 0u) {
                cols = (uint8_t)(cols | closed[r]);
            }
        }
        for (r = 0; r < 4u; r++) {
            if ((closed[r] & cols) != 0u) {
                rows = (uint8_t)(rows | (1u << r));
            }
        }
    }
    return cols;
}

/* The latest touch that had begun (or, with opened, had ended) by this time. */
static touch_t *touch_of(uint8_t key, uint64_t at_ms, bool opened)
{
    uint64_t us = at_ms * 1000u + 1000u; /* the time stamp is cut to whole ms */
    size_t i;

    for (i = P.touches; i-- > 0u;) {
        touch_t *t = &P.touch[i];

        if (t->key == key && (opened ? t->up : t->down) <= us) {
            return t;
        }
    }
    return NULL;
}

/* The touch before it, if the contact was open for less than gap_us between
 * the two: the scan may then see one long touch. */
static touch_t *joined_to(touch_t *t, uint64_t gap_us)
{
    touch_t *e = t;

    while (t != NULL && e != P.touch) {
        e--;
        if (e->key == t->key) {
            if (t->down - e->open >= gap_us) {
                break;
            }
            t = e;
        }
    }
    return t;
}

static void one_event(const sb_keypad_event_t *ev)
{
    uint8_t i;
    belief_t *b;
    touch_t *t;

    fz_say("    event %d of key %d at %llu ms", (int)ev->type, (int)ev->key,
           (unsigned long long)ev->at);
    FZ_CHECK(ev->at >= P.last_at, "events out of order");
    P.last_at = ev->at;
    if (ev->type == SB_KEYPAD_EV_OVERFLOW) {
        FZ_CHECK(ev->key == SB_KEY_NONE, "an overflow with a key");
        P.overflows++;
        for (i = 0; i < KEYS; i++) {
            P.key[i].down = false;
            P.key[i].stuck = false;
        }
        return;
    }
    FZ_CHECK(ev->key > SB_KEY_NONE && ev->key < SB_KEY_COUNT, "key %d", (int)ev->key);
    i = position_of(ev->key);
    b = &P.key[i];
    switch (ev->type) {
    case SB_KEYPAD_EV_PRESS:
        FZ_CHECK(!b->down && !b->stuck, "a key is pressed twice");
        b->down = true;
        b->since = ev->at;
        b->repeat = 0;
        if (P.physical) {
            t = touch_of(i, ev->at, false);
            FZ_CHECK(t != NULL && ev->at * 1000u <= t->open + BOUNCE_US,
                     "a press of key %d that nobody touched", (int)ev->key);
            t = joined_to(t, BOUNCE_US + 1000u);
            FZ_CHECK(ev->at * 1000u + 1000u >= t->down + SHORTEST_US,
                     "a press of key %d after a touch too short", (int)ev->key);
            t->presses++;
            FZ_CHECK(t->presses == 1u, "one touch, two presses");
        }
        break;
    case SB_KEYPAD_EV_RELEASE:
        FZ_CHECK(b->down, "a release without a press");
        b->down = false;
        if (P.physical) {
            t = touch_of(i, ev->at, true);
            FZ_CHECK(t != NULL, "key %d is released while it is held", (int)ev->key);
            t->releases++;
        }
        break;
    case SB_KEYPAD_EV_REPEAT:
        FZ_CHECK(ev->key == SB_KEY_CLEAR && b->down, "a repeat of key %d", (int)ev->key);
        FZ_CHECK(ev->at >= b->since + SB_KEYPAD_REPEAT_DELAY_MS && ev->at > b->repeat,
                 "a repeat too early");
        b->repeat = ev->at;
        break;
    case SB_KEYPAD_EV_STUCK:
        FZ_CHECK(!b->stuck && (!b->down || ev->at >= b->since + SB_KEYPAD_STUCK_MS),
                 "stuck too early");
        b->down = false;
        b->stuck = true;
        if (P.physical) {
            t = joined_to(touch_of(i, ev->at, false), PRESS_MAX_US);
            FZ_CHECK(P.touches >= 3u ||
                         (t != NULL && ev->at * 1000u >= t->down + SB_KEYPAD_STUCK_MS * 1000u),
                     "key %d is not stuck", (int)ev->key);
            if (t != NULL) {
                t->stucks++;
            }
        }
        break;
    case SB_KEYPAD_EV_STUCK_CLEARED:
        FZ_CHECK(b->stuck, "a fault ends that never was");
        b->stuck = false;
        if (P.physical) {
            t = touch_of(i, ev->at, true);
            if (t != NULL) {
                t->cleared++;
            }
        }
        break;
    case SB_KEYPAD_EV_NONE:
    case SB_KEYPAD_EV_OVERFLOW:
    default: FZ_CHECK(false, "event %d", (int)ev->type); break;
    }
}

static void read_events(unsigned most)
{
    sb_keypad_event_t ev;

    while (most-- > 0u && sb_keypad_pop(&P.kp, &ev)) {
        one_event(&ev);
    }
}

/* With an empty queue the reader and the component must agree. */
static void compare_belief(void)
{
    uint8_t i;

    for (i = 0; i < KEYS; i++) {
        sb_key_t k = sb_keypad_key_at((uint8_t)(i / 4u), (uint8_t)(i % 4u));

        FZ_CHECK(sb_keypad_is_down(&P.kp, k) == P.key[i].down &&
                     sb_keypad_is_stuck(&P.kp, k) == P.key[i].stuck,
                 "key %d: the queue tells another story", (int)k);
    }
}

/* Any levels at any time: nothing but order and bounds can be promised. */
static void keypad_wild(fz_in_t *in)
{
    uint64_t now = fz_u16(in);
    uint8_t row = sb_keypad_first_row(&P.kp);
    uint8_t held = 0xFF;

    while (!fz_end(in)) {
        uint8_t op = fz_u8(in);
        unsigned n = 1u + (op >> 4);

        if ((op & 3u) == 0u) {
            held = fz_u8(in);
        }
        if ((op & 12u) == 4u) {
            now += fz_u16(in);
        } else if ((op & 12u) == 8u) {
            now -= now > 100u ? fz_below(in, 100) : 0u;
        }
        while (n-- > 0u) {
            now += 1u;
            row = sb_keypad_scan(&P.kp, held, now);
            FZ_CHECK(row < SB_KEYPAD_ROWS, "row %u", (unsigned)row);
        }
        if ((op & 2u) != 0u) {
            read_events(3);
        }
    }
    read_events(1000);
    compare_belief();
    P.last_at = 0;
}

static unsigned others_near(size_t me, uint64_t from, uint64_t to)
{
    uint16_t seen = 0;
    unsigned n = 0;
    size_t i;

    for (i = 0; i < P.touches; i++) {
        const touch_t *t = &P.touch[i];

        if (i != me && t->key != P.touch[me].key && t->down < to + APART_US &&
            from < t->open + APART_US && ((unsigned)seen >> t->key & 1u) == 0u) {
            seen = (uint16_t)(seen | (1u << t->key));
            n++;
        }
    }
    return n;
}

static bool same_key_near(size_t me)
{
    size_t i;

    for (i = 0; i < P.touches; i++) {
        const touch_t *t = &P.touch[i];

        if (i != me && t->key == P.touch[me].key && t->down < P.touch[me].open + APART_US &&
            P.touch[me].down < t->open + APART_US) {
            return true;
        }
    }
    return false;
}

static uint64_t plan_touches(fz_in_t *in)
{
    uint64_t at = 100000u;
    uint64_t end = at;

    while (!fz_end(in) && P.touches < TOUCH_MAX && end < 40000000u) {
        touch_t *t = &P.touch[P.touches];
        uint8_t kind = fz_u8(in);
        uint64_t hold;
        size_t i;
        bool busy = false;

        t->key = (uint8_t)(fz_u8(in) % KEYS);
        at += (uint64_t)fz_u8(in) * ((kind & 1u) != 0u ? 1500u : 100u);
        t->down = at;
        t->steady = at + (uint64_t)fz_u8(in) * BOUNCE_US / 255u;
        switch (kind >> 1 & 7u) {
        case 0: hold = (uint64_t)fz_u8(in) * 100u; break;                  /* up to 25 ms */
        case 1: hold = 400000u + (uint64_t)fz_u8(in) * 10000u; break;      /* 0.4 to 3 s */
        case 2: hold = (kind & 128u) != 0u ? 10100000u : 9900000u; break;  /* about 10 s */
        default: hold = 20000u + (uint64_t)fz_u8(in) * 1000u; break;       /* a finger */
        }
        t->up = t->steady + hold;
        t->open = t->up + (uint64_t)fz_u8(in) * BOUNCE_US / 255u;
        t->noise = fz_u16(in);
        t->noise = t->noise * 0x10001u ^ 0x5A5A0000u;
        for (i = 0; i < P.touches; i++) { /* a contact cannot close twice at once */
            busy = busy || (P.touch[i].key == t->key && t->down <= P.touch[i].open);
        }
        if (!busy) {
            fz_say("  key %d: %llu to %llu us (bounce %llu and %llu)",
                   (int)sb_keypad_key_at(t->key / 4u, t->key % 4u), (unsigned long long)t->down,
                   (unsigned long long)t->up, (unsigned long long)(t->steady - t->down),
                   (unsigned long long)(t->open - t->up));
            end = t->open > end ? t->open : end;
            P.touches++;
        }
    }
    return end;
}

static void check_touches(void)
{
    size_t i;

    for (i = 0; i < P.touches; i++) {
        const touch_t *t = &P.touch[i];
        uint64_t held = t->up - t->steady;

        if (held < 20000u || P.overflows > 0u || same_key_near(i) ||
            others_near(i, t->down, t->open) > 1u) {
            continue;
        }
        FZ_CHECK(t->presses == 1u, "touch %zu of key %u gave %u presses", i, (unsigned)t->key,
                 t->presses);
        if (held < 9900000u) {
            FZ_CHECK(t->releases == 1u && t->stucks == 0u, "touch %zu gave %u releases", i,
                     t->releases);
        } else if (held > 10050000u) {
            FZ_CHECK(t->releases == 0u && t->stucks == 1u && t->cleared == 1u,
                     "touch %zu: stuck %u times, cleared %u times", i, t->stucks, t->cleared);
        }
    }
}

static void run_keypad(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    uint8_t mode = fz_u8(&in);
    unsigned pop_every = (mode & 6u) == 6u ? 1500u : 1u + (mode & 6u) * 5u;
    fz_rng_t jitter = fz_fork(&in);
    uint64_t tick;
    uint64_t end;
    uint64_t us;
    uint8_t row;
    uint8_t i;

    memset(&P, 0, sizeof P);
    sb_keypad_init(&P.kp);
    if ((mode & 1u) != 0u) {
        keypad_wild(&in);
        memset(&P, 0, sizeof P);
        sb_keypad_init(&P.kp);
    }
    P.physical = true;
    end = plan_touches(&in);
    row = sb_keypad_first_row(&P.kp);
    for (tick = 1; tick * 1000u < end + 200000u; tick++) {
        /* Within a millisecond of its place, never before the one before. */
        us = tick * 1000u + ((mode & 8u) != 0u ? fz_rnd(&jitter, 900) : 0u);
        row = sb_keypad_scan(&P.kp, (uint8_t)~columns(row, us), us / 1000u);
        FZ_CHECK(row < SB_KEYPAD_ROWS, "row %u", (unsigned)row);
        if (tick % pop_every == 0u) {
            read_events(1000);
            compare_belief();
        }
    }
    read_events(1000);
    compare_belief();
    FZ_CHECK(sb_keypad_closed_mask(&P.kp) == 0u, "a key is closed that nobody holds");
    FZ_CHECK((sb_keypad_dropped(&P.kp) > 0u) == (P.overflows > 0u), "events lost in silence");
    check_touches();

    /* Whatever happened, every key works now. */
    for (i = 0; i < KEYS; i++) {
        P.touches = 1;
        P.overflows = 0;
        memset(&P.touch[0], 0, sizeof P.touch[0]);
        P.touch[0].key = i;
        P.touch[0].down = tick * 1000u + 5000u;
        P.touch[0].steady = P.touch[0].down + BOUNCE_US;
        P.touch[0].up = P.touch[0].steady + 20000u;
        P.touch[0].open = P.touch[0].up + BOUNCE_US;
        P.touch[0].noise = 0x5A5A5A5Au;
        end = P.touch[0].open + 60000u;
        for (; tick * 1000u < end; tick++) {
            row = sb_keypad_scan(&P.kp, (uint8_t)~columns(row, tick * 1000u), tick);
            read_events(4);
            FZ_CHECK(tick * 1000u < P.touch[0].down + PRESS_MAX_US || P.touch[0].presses == 1u,
                     "key %u takes too long", (unsigned)i);
        }
        FZ_CHECK(P.touch[0].presses == 1u && P.touch[0].releases == 1u, "key %u does not work",
                 (unsigned)i);
    }
}

static void seed_keypad(void)
{
    static const uint8_t taps[] = { 8, 1, 2, 7, 0, 200, 90, 60, 90, 1, 2, 7, 5, 200, 90, 60, 90,
                                    1, 2, 7, 15, 200, 90, 60, 90, 1, 2 };
    static const uint8_t three[] = { 0, 1, 2, 6, 0, 90, 9, 200, 9, 1, 2, 6, 1, 90, 9, 200, 9,
                                     1, 2, 6, 5, 90, 9, 200, 9, 1, 2 };
    static const uint8_t held[] = { 0, 1, 2, 5, 3, 90, 9, 200, 9, 1, 2 };
    static const uint8_t slow[] = { 6, 1, 2, 7, 0, 60, 9, 20, 9, 1, 2, 7, 5, 60, 9, 20, 9, 1, 2 };

    fz_seed(taps, sizeof taps);
    fz_seed(three, sizeof three);
    fz_seed(held, sizeof held);
    fz_seed(slow, sizeof slow);
}

/* ======================================================================= */
/* amount                                                                  */
/* ======================================================================= */

/* The value of the text as typed. */
static uint64_t value_of_text(const char *text)
{
    uint64_t v = 0;
    unsigned decimals = 0;
    bool dot = false;

    for (; *text != '\0'; text++) {
        if (*text == '.') {
            dot = true;
        } else {
            v = v * 10u + (uint64_t)(*text - '0');
            decimals += dot ? 1u : 0u;
        }
    }
    while (decimals++ < 2u) {
        v *= 10u;
    }
    return v;
}

/* Indian grouping, written the slow way. */
static void group(const char *plain, char *out)
{
    size_t digits = strcspn(plain, ".");
    size_t i;

    for (i = 0; plain[i] != '\0'; i++) {
        size_t left = i < digits ? digits - i : 0u; /* digits from here to the point */

        if (i > 0u && (left == 3u || left == 5u || left == 7u || left == 9u)) {
            *out++ = ',';
        }
        *out++ = plain[i];
    }
    *out = '\0';
}

static void check_amount(const sb_amount_t *a, const char *typed)
{
    char *text = malloc(SB_AMOUNT_ENTRY_TEXT_SIZE);
    char want[32];
    uint64_t v = value_of_text(typed);
    size_t n;

    FZ_CHECK(text != NULL, "no memory");
    n = sb_amount_entry_text(a, false, text, SB_AMOUNT_ENTRY_TEXT_SIZE);
    FZ_CHECK(strcmp(text, typed) == 0 && n == strlen(typed), "\"%s\", typed was \"%s\"", text,
             typed);
    n = sb_amount_entry_text(a, true, text, SB_AMOUNT_ENTRY_TEXT_SIZE);
    group(typed, want);
    FZ_CHECK(strcmp(text, want) == 0 && n == strlen(want), "\"%s\" for \"%s\"", text, typed);
    FZ_CHECK(sb_amount_value(a) == v && v <= SB_PAISE_HARD_MAX, "%llu paise for \"%s\"",
             (unsigned long long)sb_amount_value(a), typed);
    FZ_CHECK(sb_amount_is_empty(a) == (typed[0] == '\0'), "empty, or not?");
    /* The final form: always two decimals. */
    n = sb_amount_format(v, text, SB_AMOUNT_FORMAT_SIZE);
    snprintf(want, sizeof want, "%llu.%02u", (unsigned long long)(v / 100u),
             (unsigned)(v % 100u));
    {
        char grouped[40];

        group(want, grouped);
        FZ_CHECK(strcmp(text, grouped) == 0 && n == strlen(grouped), "%s, not %s", text, grouped);
    }
    free(text);
}

static void run_amount(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);
    sb_amount_t a;
    char typed[20] = "";
    uint64_t min = 100;
    uint64_t max = 10000000;

    sb_amount_init(&a, min, max);
    while (!fz_end(&in)) {
        uint8_t op = fz_u8(&in);
        size_t n = strlen(typed);

        if (op >= 240u) { /* new limits from the server */
            uint64_t lo = fz_edge(&r);
            uint64_t hi = fz_edge(&r);
            bool ok = lo >= 1u && lo <= hi && hi <= SB_PAISE_HARD_MAX;

            FZ_CHECK(sb_amount_set_limits(&a, lo, hi) == ok, "limits %llu to %llu",
                     (unsigned long long)lo, (unsigned long long)hi);
            if (ok) {
                min = lo;
                max = hi;
            }
        } else if (op >= 236u) {
            sb_amount_reset(&a);
            typed[0] = '\0';
        } else {
            sb_key_t key = (sb_key_t)(op % (SB_KEY_COUNT + 2u));
            int digit = sb_key_digit(key);
            sb_amount_key_result_t got = sb_amount_key(&a, key);
            sb_amount_key_result_t want = SB_AMOUNT_KEY_NONE;
            const char *dot = strchr(typed, '.');
            uint64_t v = value_of_text(typed);

            if (digit >= 0 && dot != NULL && strlen(dot) == 3u) {
                want = SB_AMOUNT_KEY_REFUSED_DECIMALS;
            } else if (digit >= 0 && !(strcmp(typed, "0") == 0 && digit == 0)) {
                char next[24];

                snprintf(next, sizeof next, "%s%d", strcmp(typed, "0") == 0 ? "" : typed, digit);
                if (value_of_text(next) > max || strcspn(next, ".") > SB_AMOUNT_MAX_INT_DIGITS) {
                    want = SB_AMOUNT_KEY_REFUSED_HIGH;
                } else {
                    want = SB_AMOUNT_KEY_EDITED;
                    snprintf(typed, sizeof typed, "%.15s", next);
                }
            } else if (key == SB_KEY_DOT) {
                want = dot != NULL ? SB_AMOUNT_KEY_REFUSED_DOT : SB_AMOUNT_KEY_EDITED;
                if (dot == NULL) {
                    snprintf(typed + n, sizeof typed - n, "%s", n == 0u ? "0." : ".");
                }
            } else if (key == SB_KEY_CLEAR && n > 0u) {
                want = SB_AMOUNT_KEY_EDITED;
                typed[n - 1u] = '\0';
            } else if (key == SB_KEY_ENTER) {
                want = n == 0u ? SB_AMOUNT_KEY_ENTER_EMPTY
                               : (v < min ? SB_AMOUNT_KEY_ENTER_LOW
                                          : (v > max ? SB_AMOUNT_KEY_ENTER_HIGH
                                                     : SB_AMOUNT_KEY_ENTER_OK));
            }
            FZ_CHECK(got == want, "key %d on \"%s\": result %d, not %d", (int)key, typed,
                     (int)got, (int)want);
        }
        fz_say("  \"%s\" (%llu to %llu)", typed, (unsigned long long)min,
               (unsigned long long)max);
        check_amount(&a, typed);
    }
}

static void seed_amount(void)
{
    static const uint8_t keys[] = { 1, 2, 2, 3, 6, 11, 6, 1, 13, 12, 12, 12, 1, 11, 11, 13 };
    static const uint8_t many[] = { 1, 2, 240, 240, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 10,
                                    10, 13 };

    fz_seed(keys, sizeof keys);
    fz_seed(many, sizeof many);
}

/* ======================================================================= */
/* power                                                                   */
/* ======================================================================= */

/* What one sample shows, from the table of the USB Type-C specification.
 * Only voltages that no hysteresis can move: other ones give -1. */
static int plain_class(uint32_t mv)
{
    if (mv <= 180u - 1u) {
        return 0;
    }
    if (mv >= 220u && mv < 645u) {
        return 1;
    }
    if (mv >= 675u && mv < 1210u) {
        return 2;
    }
    if (mv >= 1250u && mv <= 2180u) {
        return 3;
    }
    return -1;
}

static void check_policy(const sb_power_t *p)
{
    sb_power_class_t c = sb_power_class(p);
    sb_power_policy_t got;

    FZ_CHECK((unsigned)c <= (unsigned)SB_POWER_3A0, "class %d", (int)c);
    sb_power_get_policy(p, &got);
    FZ_CHECK(got.limited == (c <= SB_POWER_DEFAULT) && got.limited == (got.warning != NULL),
             "class %d, limited %d", (int)c, (int)got.limited);
    FZ_CHECK(got.backlight_max_pct == (got.limited ? p->cfg.limited_backlight_pct : 100u) &&
                 got.volume_max_pct == (got.limited ? p->cfg.limited_volume_pct : 100u),
             "caps %u and %u", (unsigned)got.backlight_max_pct, (unsigned)got.volume_max_pct);
    FZ_CHECK(sb_power_status_string(c) != NULL && sb_power_active_cc(p) <= 2u, "power");
}

static void run_power(const uint8_t *data, size_t len)
{
    static const uint16_t levels[] = { 0, 150, 179, 180, 199, 200, 219, 220, 250, 410, 610, 644,
                                       645, 660, 674, 675, 700, 920, 1160, 1209, 1210, 1230, 1249,
                                       1250, 1310, 1680, 2040, 2180, 2181, 2200, 2219, 2220, 3300 };
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);
    sb_power_t p;
    sb_power_cfg_t cfg;
    uint8_t opt = fz_u8(&in);
    uint64_t now = fz_u16(&in);
    uint64_t weaker[4] = { 0, 0, 0, 0 };  /* ms of an unbroken showing of less than k */
    uint64_t showing[4] = { 0, 0, 0, 0 }; /* ms since k was first shown, breaks and all */
    uint64_t before = 0;
    int last = -1;
    bool first = true;
    unsigned k;

    sb_power_cfg_default(&cfg);
    if ((opt & 1u) != 0u) {
        bool ok;

        cfg.sample_period_ms = (uint16_t)fz_below(&in, 60);
        cfg.upgrade_ms = (uint16_t)(fz_u16(&in) >> (opt >> 1 & 7u));
        cfg.downgrade_ms = (uint16_t)fz_below(&in, 60);
        cfg.max_gap_ms = (uint16_t)fz_below(&in, 100);
        cfg.over_mv = (uint16_t)(2060u + fz_below(&in, 100));
        cfg.limited_backlight_pct = (uint8_t)fz_below(&in, 110);
        cfg.limited_volume_pct = (uint8_t)fz_below(&in, 110);
        ok = cfg.sample_period_ms >= 1u && cfg.downgrade_ms >= 10u &&
             cfg.downgrade_ms + cfg.sample_period_ms <= 40 && cfg.upgrade_ms >= cfg.downgrade_ms &&
             cfg.max_gap_ms >= cfg.sample_period_ms && cfg.over_mv >= 2080u &&
             cfg.limited_backlight_pct <= 100u && cfg.limited_volume_pct <= 100u;
        FZ_CHECK(sb_power_cfg_valid(&cfg) == ok && sb_power_init(&p, &cfg) == ok, "configuration");
        cfg = p.cfg;
    } else {
        FZ_CHECK(sb_power_init(&p, NULL), "sb_power_init");
    }
    FZ_CHECK(sb_power_class(&p) == SB_POWER_NONE, "strong before anything was seen");
    check_policy(&p);

    while (!fz_end(&in)) {
        uint8_t op = fz_u8(&in);
        uint32_t cc1 = levels[fz_below(&in, sizeof levels / sizeof levels[0])];
        uint32_t cc2 = (op & 3u) == 0u ? levels[fz_below(&in, sizeof levels / sizeof levels[0])]
                                       : 0u;
        unsigned repeat = 1u + ((op & 4u) != 0u ? fz_u8(&in) : 0u);
        uint32_t step = (op & 24u) == 24u ? fz_below(&in, 200) : cfg.sample_period_ms;

        if ((op & 32u) != 0u) { /* the plug the other way round */
            uint32_t t = cc1;

            cc1 = cc2;
            cc2 = t;
        }
        if ((op & 192u) == 192u) {
            cc1 = (uint32_t)fz_edge(&r);
        }
        while (repeat-- > 0u) {
            sb_power_class_t was = sb_power_class(&p);
            int c1 = plain_class(cc1);
            int c2 = plain_class(cc2);
            int shows = c1 < 0 || c2 < 0 ? -1 : (c1 > 0 && c2 > 0 ? 1 : (c1 > c2 ? c1 : c2));
            uint64_t dt;
            bool gap;
            bool changed;
            sb_power_class_t c;

            now += step;
            if ((op & 24u) == 16u && now > 50u) {
                now -= 50u; /* a clock that jumps back must be held */
            }
            changed = sb_power_sample(&p, cc1, cc2, now);
            c = sb_power_class(&p);
            dt = first || now <= before ? 0u : now - before;
            before = now > before ? now : before;
            gap = first || dt > cfg.max_gap_ms;
            first = false;
            FZ_CHECK(changed == (c != was), "a change that is not reported");
            for (k = 1; k <= 3u; k++) {
                /* Time counts for what the sample before showed. */
                if (last >= 0 && last < (int)k && !gap) {
                    weaker[k] += dt;
                } else if (last < 0 || last >= (int)k) {
                    weaker[k] = 0;
                }
                showing[k] = gap || showing[k] == 0u ? 0u : showing[k] + dt;
                if (shows < 0 || shows >= (int)k) {
                    showing[k] += showing[k] == 0u ? 1u : 0u; /* the first one */
                }
                /* A weaker source is obeyed within downgrade_ms (tSinkAdj). */
                FZ_CHECK(!(shows >= 0 && shows < (int)k && last >= 0 &&
                           weaker[k] >= cfg.downgrade_ms && c >= (sb_power_class_t)k),
                         "class %d after %llu ms of less", (int)c, (unsigned long long)weaker[k]);
                /* A stronger one only after upgrade_ms, on a sample that shows it. */
                if ((int)was < (int)k && (int)c >= (int)k) {
                    FZ_CHECK(shows < 0 || shows >= (int)k, "class %d on a sample of %d", (int)c,
                             shows);
                    FZ_CHECK(showing[k] >= cfg.upgrade_ms, "class %d after %llu ms", (int)c,
                             (unsigned long long)showing[k]);
                }
            }
            last = shows;
            check_policy(&p);
            if (repeat % 16u == 0u) {
                fz_say("  %llu ms: %u and %u mV, class %d", (unsigned long long)now,
                       (unsigned)cc1, (unsigned)cc2, (int)c);
            }
        }
    }
    /* A good source after all of that is seen as one, and its loss too. */
    now = before;
    for (k = 0; k < cfg.upgrade_ms + 200u; k += cfg.sample_period_ms) {
        now += cfg.sample_period_ms;
        (void)sb_power_sample(&p, 1680, 0, now);
    }
    if (sb_power_class(&p) != SB_POWER_3A0) {
        FZ_CHECK(fz_known("slow-upgrade"), "3 A are not seen after %u ms and more: class %d",
                 (unsigned)cfg.upgrade_ms, (int)sb_power_class(&p));
        for (k = 0; k < cfg.upgrade_ms + 200u; k += cfg.sample_period_ms) {
            now += cfg.sample_period_ms;
            (void)sb_power_sample(&p, 1680, 0, now);
        }
    }
    FZ_CHECK(sb_power_class(&p) == SB_POWER_3A0 && sb_power_active_cc(&p) == 1u &&
                 sb_power_flags(&p) == 0u,
             "3 A are not seen: class %d", (int)sb_power_class(&p));
    for (k = 0; k <= cfg.downgrade_ms; k += cfg.sample_period_ms) {
        now += cfg.sample_period_ms;
        (void)sb_power_sample(&p, 410, 0, now);
    }
    now += cfg.sample_period_ms;
    (void)sb_power_sample(&p, 410, 0, now);
    FZ_CHECK(sb_power_class(&p) == SB_POWER_DEFAULT, "a weak source is not seen");
    /* The divider: any reading gives a number, and never more in the doubtful
     * range than the highest "500 mA" voltage. */
    {
        uint32_t sense = (uint32_t)fz_edge(&r);
        uint32_t num = (uint32_t)fz_edge(&r);
        uint32_t den = (uint32_t)fz_edge(&r);
        uint32_t decide = (uint32_t)fz_edge(&r);
        uint32_t dead = (uint32_t)fz_edge(&r);
        uint32_t cc = sb_power_cc_from_sense(sense, num, den, decide, dead);

        FZ_CHECK(den != 0u || cc == 0u, "a divider by zero");
        FZ_CHECK(sense > (uint64_t)decide + dead || cc <= SB_POWER_VRD_USB_MAX_MV,
                 "%u mV from a doubtful reading", (unsigned)cc);
    }
}

static void seed_power(void)
{
    static const uint8_t plug[] = { 1, 2, 0, 0, 0, 5, 25, 60, 5, 9, 60, 5, 17, 60, 5, 0, 60 };

    fz_seed(plug, sizeof plug);
}

/* ======================================================================= */
/* chord                                                                   */
/* ======================================================================= */

static void run_chord(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    uint64_t start = fz_u16(&in);
    uint64_t now = start;
    bool held_all = true; /* at every look since the start plus 1.5 s */
    bool looked = false;
    sb_chord_state_t was = SB_CHORD_WAITING;
    sb_chord_t c;

    sb_chord_init(&c, start);
    while (!fz_end(&in)) {
        uint8_t op = fz_u8(&in);
        bool both = (op & 1u) != 0u;
        bool changed;

        now += (uint64_t)(op >> 1) * ((op & 2u) != 0u ? 40u : 1u);
        changed = sb_chord_step(&c, both, now);
        FZ_CHECK(changed == (c.state != was), "a change that is not reported");
        FZ_CHECK(c.state >= was || was == SB_CHORD_OFF, "the chord goes back");
        FZ_CHECK(was != SB_CHORD_OFF || c.state == SB_CHORD_OFF, "off, and on again");
        if (now - start >= SB_CHORD_START_MS && was != SB_CHORD_DONE) {
            held_all = held_all && both;
            looked = true;
        }
        FZ_CHECK(c.state != SB_CHORD_DONE ||
                     (held_all && looked && now - start >= SB_CHORD_HOLD_MS),
                 "a factory reset that nobody asked for");
        FZ_CHECK(c.state != SB_CHORD_HELD || (held_all && looked), "held, but it was let go");
        was = c.state;
    }
}

static void seed_chord(void)
{
    static const uint8_t held[] = { 0, 0, 255, 255, 255, 255, 255 };

    fz_seed(held, sizeof held);
}

/* ======================================================================= */
/* wsmsg                                                                   */
/* ======================================================================= */

#define WS_CAP (SB_WSMSG_MAX + 4000u)

static void run_wsmsg(const uint8_t *data, size_t len)
{
    static uint8_t sent[WS_CAP];
    static sb_wsmsg_t w;
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);
    bool open = false; /* a message has begun */
    uint8_t op = 0;
    size_t total = 0;
    size_t i;

    sb_wsmsg_reset(&w);
    for (i = 0; i < sizeof sent; i++) {
        sent[i] = (uint8_t)fz_rnd64(&r);
    }
    while (!fz_end(&in)) {
        uint8_t how = fz_u8(&in);
        uint8_t code = (how & 1u) != 0u && !open ? 1u + (how >> 1 & 1u) : (uint8_t)(how >> 1 & 3u);
        bool fin = (how & 8u) != 0u;
        size_t frame = (how & 16u) != 0u ? fz_u16(&in) % 4200u : fz_u8(&in);
        size_t at = 0;
        sb_wsmsg_result_t got = SB_WSMSG_MORE;
        bool legal = open ? code == 0u : (code == 1u || code == 2u);

        if ((how & 32u) != 0u && open) {
            code = 0;
            legal = true;
        }
        if (total + frame > sizeof sent) {
            frame = sizeof sent - total;
        }
        if (legal && !open) {
            op = code;
            total = 0;
            open = true;
        }
        fz_say("  frame: op %u, fin %d, %zu bytes", (unsigned)code, (int)fin, frame);
        do { /* the transport delivers it in pieces */
            size_t piece = frame - at;
            size_t say_at = at;
            uint8_t *exact;

            if (piece > 1u && (how & 64u) != 0u) {
                piece = 1u + fz_below(&in, (uint32_t)piece);
            }
            if ((how & 128u) != 0u && fz_chance(&in, 5)) {
                say_at = at + 1u + fz_below(&in, 3); /* a piece is missing */
            }
            exact = fz_exact(sent + total, piece);
            got = sb_wsmsg_feed(&w, code, fin, frame, say_at, exact, piece);
            free(exact);
            if (!legal || say_at != at) {
                FZ_CHECK(got == SB_WSMSG_ERROR, "a broken message was accepted");
                break;
            }
            at += piece;
            total += piece;
            FZ_CHECK(got == (at == frame && fin ? SB_WSMSG_DONE : SB_WSMSG_MORE), "result %d",
                     (int)got);
        } while (at < frame);
        if (got == SB_WSMSG_ERROR) {
            FZ_CHECK(!w.open && !w.in_frame && w.len == 0u, "something is left of it");
            open = false;
            total = 0;
            continue;
        }
        i = total < SB_WSMSG_MAX ? total : SB_WSMSG_MAX;
        FZ_CHECK(w.len == i && memcmp(w.buf, sent, i) == 0 && w.op == op &&
                     w.too_long == (total > SB_WSMSG_MAX),
                 "%zu bytes arrived of %zu", w.len, total);
        if (got == SB_WSMSG_DONE) {
            open = false;
            total = 0;
        }
    }
}

static void seed_wsmsg(void)
{
    static const uint8_t parts[] = { 1, 2, 1, 40, 32, 60, 40, 9, 9, 88, 0, 16, 3, 3, 3 };
    static const uint8_t large[] = { 1, 2, 27, 33, 16, 16, 33, 16, 56, 200, 1 };

    fz_seed(parts, sizeof parts);
    fz_seed(large, sizeof large);
}

/* ======================================================================= */
/* setup                                                                   */
/* ======================================================================= */

/* The parts of app.c that matter here. */
typedef struct {
    sb_setup_t s;
    uint64_t now;
    bool have_wifi;   /* a network is stored */
    bool joined;      /* told to be on a network, stored or being tried */
    bool stored_here; /* stored by this set-up, and not given up since */
    unsigned failures;
    uint64_t quiet_since;
} shop_t;

static void shop_do(shop_t *a, sb_setup_do_t what)
{
    switch (what) {
    case SB_SETUP_DO_STORE:
        a->have_wifi = true;
        a->stored_here = true;
        break;
    case SB_SETUP_DO_STOP:
        a->joined = false;
#ifdef FUZZ_SETUP_REJOINS
        a->joined = a->s.stored; /* back to the one that worked */
#endif
        break;
    case SB_SETUP_DO_CLOSE: a->joined = a->have_wifi; break;
    case SB_SETUP_DO_NOTHING:
    default: break;
    }
}

static void shop_open(shop_t *a, bool from_menu)
{
    static const uint8_t random[SB_SETUP_RANDOM_BYTES] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    char *qr = malloc(SB_SETUP_QR_SIZE);

    sb_setup_open(&a->s, "0123456789abcdef", random, from_menu, a->now);
    a->joined = false;
    a->stored_here = false;
    a->quiet_since = a->now;
    FZ_CHECK(qr != NULL && sb_setup_wifi_qr(&a->s, qr, SB_SETUP_QR_SIZE) &&
                 strncmp(qr, "WIFI:T:WPA;S:soundbox-cdef;P:", 29) == 0,
             "no QR for the access point");
    free(qr);
}

static void shop_pass(shop_t *a, uint64_t ms)
{
    uint64_t end = a->now + ms;

    while (a->now < end) {
        sb_setup_step_t before = a->s.step;
        bool from_menu = a->s.from_menu;

        a->now += 250u;
        shop_do(a, sb_setup_tick(&a->s, a->now));
        if (before != a->s.step) {
            a->quiet_since = a->now;
        }
        /* The promises of sb_setup.h about time. */
        FZ_CHECK(a->s.step != SB_SETUP_TRYING || a->now - a->quiet_since <= SB_SETUP_JOIN_MS,
                 "trying for ever");
        FZ_CHECK(a->s.step != SB_SETUP_CHECKING || a->now - a->quiet_since <= SB_SETUP_CHECK_MS,
                 "checking for ever");
        FZ_CHECK(!sb_setup_is_open(&a->s) || !a->s.from_menu ||
                     a->now - a->quiet_since <= SB_SETUP_IDLE_MS,
                 "set-up from the menu stays open");
        FZ_CHECK(before == a->s.step || from_menu || a->s.step == SB_SETUP_FAILED,
                 "with no Wi-Fi stored, set-up closed by itself");
    }
}

static void check_setup(const shop_t *a)
{
    const sb_setup_t *s = &a->s;

    FZ_CHECK((unsigned)s->step <= (unsigned)SB_SETUP_FAILED, "step %d", (int)s->step);
    FZ_CHECK((s->why != SB_SETUP_WHY_NONE) == (s->step == SB_SETUP_FAILED), "step %d, reason %d",
             (int)s->step, (int)s->why);
    FZ_CHECK(sb_setup_is_open(s) || (s->ap_pass[0] == '\0' && s->token[0] == '\0'),
             "the password outlives the set-up");
    FZ_CHECK(!sb_setup_is_open(s) || (strlen(s->ap_pass) == SB_SETUP_AP_PASS_CHARS &&
                                      strlen(s->token) == SB_SETUP_TOKEN_CHARS),
             "no password");
}

static void run_setup(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    shop_t a;

    memset(&a, 0, sizeof a);
    a.now = 1000;
    a.have_wifi = fz_chance(&in, 50);
    a.joined = a.have_wifi;
    if (!a.have_wifi) {
        shop_open(&a, false);
    }
    while (!fz_end(&in)) {
        sb_setup_step_t before = a.s.step;
        uint8_t op = fz_u8(&in);

        switch (op % 9u) {
        case 0: /* Menu */
            if (!sb_setup_is_open(&a.s)) {
                shop_open(&a, a.have_wifi);
            }
            break;
        case 1: /* Cancel */
            if (sb_setup_is_open(&a.s) && a.s.from_menu) {
                sb_setup_close(&a.s);
                shop_do(&a, SB_SETUP_DO_CLOSE);
            }
            break;
        case 2: sb_setup_on_phone(&a.s, true, a.now); break;
        case 3: sb_setup_on_phone(&a.s, false, a.now); break;
        case 4: /* a valid form; it comes from the page, so a set-up is open */
            if (sb_setup_is_open(&a.s) && sb_setup_on_form(&a.s, a.now)) {
                a.joined = true;
                a.stored_here = false;
                a.failures = 0;
            }
            break;
        case 5: /* the network gives an address */
            if (a.joined) {
                shop_do(&a, sb_setup_on_address(&a.s, a.now));
            }
            break;
        case 6: /* it does not, or no longer */
            if (a.joined && ++a.failures >= 2u) {
                shop_do(&a, sb_setup_on_join_failed(
                                &a.s, (sb_setup_why_t)(1u + (op >> 4) % 3u), a.now));
            }
            break;
        case 7: /* the backend answers */
            if (a.joined && a.have_wifi && a.s.step != SB_SETUP_TRYING) {
                shop_do(&a, sb_setup_on_server(&a.s, a.now));
                FZ_CHECK(!sb_setup_is_open(&a.s) || !a.stored_here || fz_known("setup-stays"),
                         "the backend answers, but the set-up stays open (step %d)",
                         (int)a.s.step);
            }
            break;
        default: shop_pass(&a, 250u << (op >> 4)); break;
        }
        if (a.s.step != before) {
            a.quiet_since = a.now;
        }
        fz_say("  event %u: step %d, reason %d, on a network %d", op % 9u, (int)a.s.step,
               (int)a.s.why, (int)a.joined);
        check_setup(&a);
    }

    /* The end: the network and the backend work, the phone has gone home. The
     * device must sell again, without anybody touching it. */
    if (a.have_wifi) {
        if (a.s.step == SB_SETUP_TRYING) {
            shop_do(&a, sb_setup_on_address(&a.s, a.now));
        }
        sb_setup_on_phone(&a.s, false, a.now);
        a.quiet_since = a.now;
        if (a.s.from_menu && a.s.step != SB_SETUP_CHECKING) {
            shop_pass(&a, SB_SETUP_IDLE_MS + 1000u);
        }
        FZ_CHECK(a.joined || fz_known("setup-left"),
                 "a network is stored, but the device does not go back to it (step %d)",
                 (int)a.s.step);
        if (a.joined && sb_setup_is_open(&a.s)) {
            shop_do(&a, sb_setup_on_server(&a.s, a.now));
            FZ_CHECK(!sb_setup_is_open(&a.s) || !a.stored_here || fz_known("setup-stays"),
                     "the set-up screen stays for ever (step %d)", (int)a.s.step);
        }
    }
}

static void seed_setup(void)
{
    static const uint8_t normal[] = { 255, 2, 4, 5, 7 };
    static const uint8_t wrong[] = { 255, 2, 4, 6, 6, 4, 5, 7 };
    static const uint8_t menu[] = { 0, 0, 2, 4, 5, 7, 0, 1 };

    fz_seed(normal, sizeof normal);
    fz_seed(wrong, sizeof wrong);
    fz_seed(menu, sizeof menu);
}

/* ---- the table ------------------------------------------------------- */

const fz_target_t fz_logic_targets[] = {
    { "keypad", "contacts that bounce, in a matrix without diodes", FZ_BYTES, 420, seed_keypad,
      run_keypad },
    { "amount", "keys to an amount", FZ_BYTES, 200, seed_amount, run_amount },
    { "power", "voltages on the CC pins to a power class", FZ_BYTES, 300, seed_power, run_power },
    { "chord", "two keys held from power-up", FZ_BYTES, 60, seed_chord, run_chord },
    { "wsmsg", "a WebSocket message from pieces", FZ_BYTES, 120, seed_wsmsg, run_wsmsg },
    { "setup", "the steps of the Wi-Fi set-up", FZ_BYTES, 60, seed_setup, run_setup },
    { NULL, NULL, FZ_BYTES, 0, NULL, NULL }
};
