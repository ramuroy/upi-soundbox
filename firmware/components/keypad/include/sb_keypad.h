/*
 * sb_keypad.h - scan and debounce logic for the 4x4 key matrix.
 *
 * Pure logic. The platform layer owns the eight GPIOs and a periodic timer.
 * This component is told what the column pins read and says which row to
 * drive next. It turns that into press, release, auto-repeat and stuck-key
 * events of logical keys (sb_key_t).
 *
 * THE MATRIX
 *   4 row lines (outputs) and 4 column lines (inputs). Each column has an
 *   external 2.2 kOhm pull-up to 3V3, and every line has 49.9 Ohm in series
 *   at the chip. A key connects its row to its column.
 *   One row at a time is driven low. A column that reads low has a closed
 *   key in the driven row. There are no diodes in the matrix.
 *
 * WHAT THE PLATFORM LAYER MUST DO
 *   1. Configure the row pins as OPEN-DRAIN outputs (or switch a row between
 *      "output low" and "input"). A row that is not being scanned must be
 *      HIGH-IMPEDANCE. It must never be driven high: with no diodes, two
 *      keys held in one column connect their two rows together, and a row
 *      driven high would then fight the row driven low (a short between two
 *      GPIOs, and a column level that means nothing).
 *   2. Before the first scan, drive row sb_keypad_first_row() low.
 *   3. Every SB_KEYPAD_TICK_MS (1 ms), in this order:
 *        a. read the four column pins (the driven row has been low since
 *           the previous tick, far longer than the settle time below);
 *        b. call sb_keypad_scan() with those levels and the time now;
 *        c. release the row that was driven and drive the row that
 *           sb_keypad_scan() returned.
 *      If the row is driven and read inside one tick instead, wait at least
 *      SB_KEYPAD_SETTLE_US after driving it. (The column rises through
 *      2.2 kOhm + 49.9 Ohm into well under 100 pF: a time constant below
 *      0.23 us, and 5 of them are 1.2 us. It falls through two times
 *      49.9 Ohm, far faster.)
 *   4. Take the events out with sb_keypad_pop(), in the same task or with
 *      the scan call locked out. This component has no locking of its own.
 *
 * DEBOUNCE: THE NUMBERS
 *   The switches (Omron B3W-4150) bounce for at most 5 ms on press and on
 *   release (SB_KEYPAD_BOUNCE_MAX_MS).
 *     scan tick                 1 ms, one row per tick
 *     full matrix period        4 ticks = 4 ms: each key is sampled every 4 ms
 *     stable count              4: a key changes state when it has read the
 *                               new state on 4 scans of its row in a row
 *     time guard                and the scan before the last of those was at
 *                               least SB_KEYPAD_GUARD_MS (6 ms) after the
 *                               first
 *   Why this tolerates 5 ms of bounce: bounce starts no later than the first
 *   sample that differs and lasts at most 5 ms. The guard puts the last two
 *   samples more than 5 ms after the first (6 ms in whole-millisecond time
 *   stamps is more than 5 ms in real time), so they see the settled contact.
 *   The guard uses the time stamps, not the tick count, so ticks that arrive
 *   late, early or in a burst can delay a key but can never make bounce
 *   pass as a press.
 *   With ticks on time (each within +/- SB_KEYPAD_TICK_JITTER_MS of its
 *   place) the third sample is at least 2 * 4 - 2 = 6 ms after the first, so
 *   a change is accepted on the fourth sample: 12 ms after the first sample
 *   that differs. Worst case from the contact first touching: 5 ms bounce
 *   + 4 ms to the next sample + 12 ms = 21 ms (plus jitter). Best: 12 ms.
 *   A closure shorter than 12 ms produces nothing.
 *
 * SEVERAL KEYS AT ONCE: PHANTOM KEYS
 *   With no diodes, three closed keys on three corners of a rectangle make
 *   the fourth corner read closed too. The matrix cannot tell which three
 *   of the four are real. The rule that makes a phantom press impossible:
 *
 *     A position that has just closed is reported only if it is the only
 *     closed position in its row OR the only closed position in its column,
 *     counting every position that is closed now or read closed in the last
 *     4 scans of its row. Otherwise it is ignored until it opens again.
 *
 *   A phantom always has a real key in its row and a real key in its
 *   column, so it never passes. A real key that completes a rectangle does
 *   not pass either (it cannot be told from the phantom), and stays ignored
 *   until released. Everything else registers: the first key, a second key
 *   while the first is held (two keys can never make a phantom), and more
 *   keys as long as no rectangle is possible. Keys are reported in the order
 *   their debounce completes.
 *   Assumptions, from the switch datasheet and from fingers: bounce is at
 *   most 5 ms, and a pressed key stays closed for at least 20 ms.
 *
 * KEYS HELD AT START-UP
 *   A key that is already closed on the first scan is not reported as a
 *   press. It is ignored until released, and reported as stuck if it stays
 *   closed for SB_KEYPAD_STUCK_MS.
 *
 * STUCK KEY
 *   A key closed for SB_KEYPAD_STUCK_MS (10 s) gives one SB_KEYPAD_EV_STUCK.
 *   That event ends the press: no release follows. The key is then ignored.
 *   When it opens, one SB_KEYPAD_EV_STUCK_CLEARED follows and the key works
 *   again. Other keys keep working while one is stuck, as far as the
 *   phantom rule allows (any single other key does).
 *
 * AUTO-REPEAT
 *   Only for Clear. While it is held: the first SB_KEYPAD_EV_REPEAT comes
 *   SB_KEYPAD_REPEAT_DELAY_MS (500 ms) after the press, then one every
 *   SB_KEYPAD_REPEAT_PERIOD_MS (125 ms, 8 per second) until the release or
 *   the stuck limit.
 *
 * EVENT QUEUE: NOTHING IS LOST SILENTLY
 *   Events wait in a queue of SB_KEYPAD_QUEUE_LEN (16). The last place is
 *   kept for one SB_KEYPAD_EV_OVERFLOW marker. If an event arrives when only
 *   that place is free, the event is dropped, the marker goes in instead
 *   (once), sb_keypad_dropped() counts it, and every key that is closed at
 *   that moment is from then on ignored until released (a key that stays
 *   closed is reported as stuck again later). On SB_KEYPAD_EV_OVERFLOW the
 *   reader must forget what it knew: treat every key as up and every stuck
 *   fault as cleared. So the reader never sees a release without its press,
 *   and never waits for a release that was dropped.
 *
 * No allocation, no recursion, no floating point. All state is in the
 * caller's sb_keypad_t.
 */
#ifndef SB_KEYPAD_H
#define SB_KEYPAD_H

#include "sb_key.h"
#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_KEYPAD_ROWS 4u
#define SB_KEYPAD_COLS 4u
#define SB_KEYPAD_KEYS (SB_KEYPAD_ROWS * SB_KEYPAD_COLS)

#define SB_KEYPAD_TICK_MS 1u          /* one row is scanned per tick */
#define SB_KEYPAD_TICK_JITTER_MS 1u   /* ticks on time: within +/- this */
#define SB_KEYPAD_SETTLE_US 10u       /* row driven -> columns valid */
#define SB_KEYPAD_BOUNCE_MAX_MS 5u    /* Omron B3W datasheet, maximum */
#define SB_KEYPAD_STABLE_COUNT 4u     /* scans of one row */
#define SB_KEYPAD_GUARD_MS 6u         /* first sample -> last but one */
#define SB_KEYPAD_REPEAT_DELAY_MS 500u
#define SB_KEYPAD_REPEAT_PERIOD_MS 125u
#define SB_KEYPAD_STUCK_MS 10000u
#define SB_KEYPAD_QUEUE_LEN 16u

/* sb_keypad.c checks these numbers against each other with static
 * assertions (guard longer than the bounce; stable count enough for the
 * guard at this scan rate). */

typedef enum {
    SB_KEYPAD_EV_NONE = 0,
    SB_KEYPAD_EV_PRESS,         /* key went down */
    SB_KEYPAD_EV_RELEASE,       /* key that was reported down went up */
    SB_KEYPAD_EV_REPEAT,        /* Clear is still held */
    SB_KEYPAD_EV_STUCK,         /* fault: key closed for SB_KEYPAD_STUCK_MS */
    SB_KEYPAD_EV_STUCK_CLEARED, /* the stuck key opened */
    SB_KEYPAD_EV_OVERFLOW       /* events were dropped; key is SB_KEY_NONE */
} sb_keypad_ev_type_t;

typedef struct {
    sb_keypad_ev_type_t type;
    sb_key_t key;
    sb_ms_t at; /* the scan time at which the event was decided */
} sb_keypad_event_t;

/* All fields are private to sb_keypad.c. */
typedef struct {
    uint8_t row;                                           /* row driven now */
    uint8_t clear_index;                                   /* position of Clear */
    bool row_started[SB_KEYPAD_ROWS];                      /* scanned at least once */
    uint8_t debounced[SB_KEYPAD_ROWS];                     /* bit c: closed */
    uint8_t hist[SB_KEYPAD_ROWS][SB_KEYPAD_STABLE_COUNT];  /* latest raw scans */
    uint8_t hist_pos[SB_KEYPAD_ROWS];
    sb_ms_t prev_scan[SB_KEYPAD_ROWS];                     /* time of latest scan */
    uint8_t count[SB_KEYPAD_KEYS];                         /* scans that differ */
    uint8_t state[SB_KEYPAD_KEYS];                         /* logical key state */
    sb_ms_t t_first[SB_KEYPAD_KEYS];                       /* first differing scan */
    sb_ms_t t_down[SB_KEYPAD_KEYS];                        /* closed since */
    sb_ms_t repeat_next;
    sb_ms_t last_now;
    sb_keypad_event_t queue[SB_KEYPAD_QUEUE_LEN];
    uint8_t q_head;
    uint8_t q_len;
    uint32_t dropped;
} sb_keypad_t;

/* Start with every key up and an empty queue. */
void sb_keypad_init(sb_keypad_t *kp);

/* The row to drive low before the first call of sb_keypad_scan(). */
uint8_t sb_keypad_first_row(const sb_keypad_t *kp);

/*
 * One scan tick.
 *   col_levels  the column pins as read, bit c for column c: 1 = high (no
 *               key), 0 = low (a key in the driven row is closed). Bits
 *               above the four columns are ignored.
 *   now         monotonic time. If it ever goes backwards it is held.
 * Returns the row to drive low until the next tick (0..3). The previous row
 * must be released to high-impedance.
 */
uint8_t sb_keypad_scan(sb_keypad_t *kp, uint8_t col_levels, sb_ms_t now);

/* Take the oldest event. Returns false when the queue is empty. */
bool sb_keypad_pop(sb_keypad_t *kp, sb_keypad_event_t *ev);

/* The key at a matrix position, SB_KEY_NONE if out of range. */
sb_key_t sb_keypad_key_at(uint8_t row, uint8_t col);

/* True while the key is reported down (pressed, not yet released or stuck). */
bool sb_keypad_is_down(const sb_keypad_t *kp, sb_key_t key);

/* True while the key is in the stuck fault. */
bool sb_keypad_is_stuck(const sb_keypad_t *kp, sb_key_t key);

/* Debounced closures for diagnostics: bit (row * 4 + col). May include
 * phantom positions. */
uint16_t sb_keypad_closed_mask(const sb_keypad_t *kp);

/* How many events were dropped because the queue was full. Saturates. */
uint32_t sb_keypad_dropped(const sb_keypad_t *kp);

#ifdef __cplusplus
}
#endif

#endif /* SB_KEYPAD_H */
