/*
 * sb_keypad.c - matrix scan, debounce, phantom-key blocking, auto-repeat and
 * stuck-key detection. The rules and the numbers are in sb_keypad.h.
 */
#include "sb_keypad.h"

#include <string.h>

/* The guard must outlast the bounce. */
_Static_assert(SB_KEYPAD_GUARD_MS > SB_KEYPAD_BOUNCE_MAX_MS,
               "the debounce guard must be longer than the switch bounce");
/* With ticks on time, the last-but-one of STABLE_COUNT samples already
 * meets the guard, so a change is accepted on sample number STABLE_COUNT. */
_Static_assert(SB_KEYPAD_STABLE_COUNT >= 3u &&
               (SB_KEYPAD_STABLE_COUNT - 2u) * SB_KEYPAD_ROWS * SB_KEYPAD_TICK_MS >=
                   SB_KEYPAD_GUARD_MS + 2u * SB_KEYPAD_TICK_JITTER_MS,
               "stable count too small for the guard at this scan rate");
_Static_assert(SB_KEYPAD_COLS <= 8u && SB_KEYPAD_ROWS <= 8u, "row masks are 8 bits wide");
_Static_assert(SB_KEYPAD_QUEUE_LEN >= 4u && SB_KEYPAD_QUEUE_LEN <= 255u, "queue size");
_Static_assert(SB_KEYPAD_REPEAT_DELAY_MS < SB_KEYPAD_STUCK_MS, "repeat must start before stuck");

/*
 * THE KEY MAP. The only place that ties a matrix position to a key.
 *
 *              col 0    col 1    col 2    col 3
 *            +--------+--------+--------+--------+
 *     row 0  |   1    |   2    |   3    | Clear  |
 *            +--------+--------+--------+--------+
 *     row 1  |   4    |   5    |   6    | Cancel |
 *            +--------+--------+--------+--------+
 *     row 2  |   7    |   8    |   9    |  Menu  |
 *            +--------+--------+--------+--------+
 *     row 3  |   .    |   0    | Repeat | Enter  |
 *            +--------+--------+--------+--------+
 *
 * Digits are laid out as on a phone. Enter is bottom right. Repeat sits
 * beside 0 because a slip onto it does no harm; Menu is kept off the digit
 * block.
 *
 * Row index 0..3 and column index 0..3 are the order in which the platform
 * layer numbers its pins. The draft pin map (hardware report, section 1.5)
 * gives rows = GPIO 7, 8, 9, 15 and columns = GPIO 16, 17, 21, 40 in that
 * order. If the board routes them differently, the board file reorders its
 * pin arrays; this table stays as the keys are seen from the front.
 */
static const sb_key_t KEY_MAP[SB_KEYPAD_ROWS][SB_KEYPAD_COLS] = {
    { SB_KEY_1,   SB_KEY_2, SB_KEY_3,      SB_KEY_CLEAR  },
    { SB_KEY_4,   SB_KEY_5, SB_KEY_6,      SB_KEY_CANCEL },
    { SB_KEY_7,   SB_KEY_8, SB_KEY_9,      SB_KEY_MENU   },
    { SB_KEY_DOT, SB_KEY_0, SB_KEY_REPEAT, SB_KEY_ENTER  },
};

/* Logical state of one position. */
enum {
    ST_UP = 0,  /* open */
    ST_DOWN,    /* closed, press reported */
    ST_BLOCKED, /* closed, not reported; ignored until it opens */
    ST_STUCK    /* closed, stuck fault reported; ignored until it opens */
};

#define COL_MASK ((uint8_t)((1u << SB_KEYPAD_COLS) - 1u))
#define NO_INDEX 0xFFu

static uint8_t key_index(uint8_t row, uint8_t col)
{
    return (uint8_t)(row * SB_KEYPAD_COLS + col);
}

static sb_key_t key_of_index(uint8_t idx)
{
    return KEY_MAP[idx / SB_KEYPAD_COLS][idx % SB_KEYPAD_COLS];
}

/* Position of a key in the matrix, NO_INDEX if it has none. */
static uint8_t index_of_key(sb_key_t key)
{
    uint8_t i;

    for (i = 0; i < SB_KEYPAD_KEYS; i++) {
        if (key_of_index(i) == key) {
            return i;
        }
    }
    return NO_INDEX;
}

/* Is the bit of column col set in a row mask? */
static bool col_bit(uint8_t mask, uint8_t col)
{
    return (((unsigned)mask >> col) & 1u) != 0u;
}

/* Time from then to now; zero if the clock went backwards. */
static sb_ms_t elapsed(sb_ms_t now, sb_ms_t then)
{
    return now >= then ? now - then : 0u;
}

/* Everything in a row that is closed now or read closed in its latest
 * SB_KEYPAD_STABLE_COUNT scans. */
static uint8_t row_seen(const sb_keypad_t *kp, uint8_t row)
{
    uint8_t seen = kp->debounced[row];
    uint8_t i;

    for (i = 0; i < SB_KEYPAD_STABLE_COUNT; i++) {
        seen |= kp->hist[row][i];
    }
    return seen;
}

/*
 * Can the position that has just closed be told from a phantom?
 * Yes if nothing else is closed in its row, or nothing else in its column.
 *
 * Nothing else in its row is proof on its own: a phantom needs a real key
 * in its own row, and that key is read by the very same samples that read
 * the phantom, so it is in the row's history for certain.
 */
static bool position_is_certain(const sb_keypad_t *kp, uint8_t row, uint8_t col)
{
    uint8_t bit = (uint8_t)(1u << col);
    uint8_t r;

    if ((row_seen(kp, row) & (uint8_t)~bit & COL_MASK) == 0u) {
        return true;
    }
    for (r = 0; r < SB_KEYPAD_ROWS; r++) {
        if (r != row && (row_seen(kp, r) & bit) != 0u) {
            return false;
        }
    }
    return true;
}

/* The queue is full: forget which keys are down. Closed keys are ignored
 * until they open; their stuck timers start again. */
static void forget_keys(sb_keypad_t *kp, sb_ms_t now)
{
    uint8_t r, c;

    for (r = 0; r < SB_KEYPAD_ROWS; r++) {
        for (c = 0; c < SB_KEYPAD_COLS; c++) {
            uint8_t idx = key_index(r, c);
            if (col_bit(kp->debounced[r], c)) {
                kp->state[idx] = ST_BLOCKED;
                kp->t_down[idx] = now;
            } else {
                kp->state[idx] = ST_UP;
            }
        }
    }
}

static void queue_put(sb_keypad_t *kp, sb_keypad_ev_type_t type, sb_key_t key, sb_ms_t now)
{
    uint8_t tail = (uint8_t)((kp->q_head + kp->q_len) % SB_KEYPAD_QUEUE_LEN);

    kp->queue[tail].type = type;
    kp->queue[tail].key = key;
    kp->queue[tail].at = now;
    kp->q_len++;
}

/*
 * Queue an event. Returns false if it had to be dropped; then the overflow
 * marker is in the queue and forget_keys() has run, so the caller must not
 * set a key state afterwards.
 */
static bool emit(sb_keypad_t *kp, sb_keypad_ev_type_t type, sb_key_t key, sb_ms_t now)
{
    if (kp->q_len < SB_KEYPAD_QUEUE_LEN - 1u) {
        queue_put(kp, type, key, now);
        return true;
    }
    if (kp->dropped < UINT32_MAX) {
        kp->dropped++;
    }
    /* q_len is LEN - 1, or LEN with the marker as the newest entry. */
    if (kp->q_len < SB_KEYPAD_QUEUE_LEN) {
        uint8_t newest = (uint8_t)((kp->q_head + kp->q_len - 1u) % SB_KEYPAD_QUEUE_LEN);
        if (kp->queue[newest].type != SB_KEYPAD_EV_OVERFLOW) {
            queue_put(kp, SB_KEYPAD_EV_OVERFLOW, SB_KEY_NONE, now);
        }
    }
    forget_keys(kp, now);
    return false;
}

/* A position has become closed (debounced). Its bit is already set. */
static void on_closed(sb_keypad_t *kp, uint8_t row, uint8_t col, sb_ms_t now)
{
    uint8_t idx = key_index(row, col);

    kp->t_down[idx] = now;
    if (!position_is_certain(kp, row, col)) {
        kp->state[idx] = ST_BLOCKED;
        return;
    }
    kp->state[idx] = ST_DOWN;
    if (idx == kp->clear_index) {
        kp->repeat_next = now + SB_KEYPAD_REPEAT_DELAY_MS;
    }
    /* If this fails, forget_keys() has already marked the key blocked. */
    (void)emit(kp, SB_KEYPAD_EV_PRESS, key_of_index(idx), now);
}

/* A position has become open (debounced). Its bit is already cleared. */
static void on_opened(sb_keypad_t *kp, uint8_t row, uint8_t col, sb_ms_t now)
{
    uint8_t idx = key_index(row, col);
    uint8_t was = kp->state[idx];

    kp->state[idx] = ST_UP;
    if (was == ST_DOWN) {
        (void)emit(kp, SB_KEYPAD_EV_RELEASE, key_of_index(idx), now);
    } else if (was == ST_STUCK) {
        (void)emit(kp, SB_KEYPAD_EV_STUCK_CLEARED, key_of_index(idx), now);
    }
}

/* One position, one scan. prev is the time of the row's previous scan. */
static void scan_position(sb_keypad_t *kp, uint8_t row, uint8_t col, bool raw_closed,
                          sb_ms_t prev, sb_ms_t now)
{
    uint8_t idx = key_index(row, col);
    uint8_t bit = (uint8_t)(1u << col);
    bool closed = (kp->debounced[row] & bit) != 0u;

    if (raw_closed == closed) {
        kp->count[idx] = 0;
        if (closed && (kp->state[idx] == ST_DOWN || kp->state[idx] == ST_BLOCKED) &&
            elapsed(now, kp->t_down[idx]) >= SB_KEYPAD_STUCK_MS) {
            kp->state[idx] = ST_STUCK;
            /* If this fails the key is blocked again and its timer restarts. */
            (void)emit(kp, SB_KEYPAD_EV_STUCK, key_of_index(idx), now);
        }
        return;
    }

    /* The reading differs from the debounced state. */
    if (kp->count[idx] == 0u) {
        kp->count[idx] = 1;
        kp->t_first[idx] = now;
        return;
    }
    if (kp->count[idx] < UINT8_MAX) {
        kp->count[idx]++;
    }
    if (kp->count[idx] < SB_KEYPAD_STABLE_COUNT ||
        elapsed(prev, kp->t_first[idx]) < SB_KEYPAD_GUARD_MS) {
        return;
    }

    /* Accepted. */
    kp->count[idx] = 0;
    if (raw_closed) {
        kp->debounced[row] = (uint8_t)(kp->debounced[row] | bit);
        on_closed(kp, row, col, now);
    } else {
        kp->debounced[row] = (uint8_t)(kp->debounced[row] & (uint8_t)~bit);
        on_opened(kp, row, col, now);
    }
}

void sb_keypad_init(sb_keypad_t *kp)
{
    if (kp == NULL) {
        return;
    }
    memset(kp, 0, sizeof *kp);
    kp->clear_index = index_of_key(SB_KEY_CLEAR);
}

uint8_t sb_keypad_first_row(const sb_keypad_t *kp)
{
    return (kp != NULL && kp->row < SB_KEYPAD_ROWS) ? kp->row : 0u;
}

uint8_t sb_keypad_scan(sb_keypad_t *kp, uint8_t col_levels, sb_ms_t now)
{
    uint8_t row;
    uint8_t raw;
    uint8_t c;

    if (kp == NULL) {
        return 0;
    }
    if (now < kp->last_now) {
        now = kp->last_now; /* the clock never goes backwards here */
    }
    kp->last_now = now;
    if (kp->row >= SB_KEYPAD_ROWS) {
        kp->row = 0; /* cannot happen; keeps every index below in range */
    }
    row = kp->row;
    raw = (uint8_t)(~col_levels) & COL_MASK; /* pressed reads low */

    if (!kp->row_started[row]) {
        /* First sight of this row: what is closed now was closed before we
         * started. Take it as closed, report nothing, ignore it until it
         * opens. */
        kp->row_started[row] = true;
        kp->debounced[row] = raw;
        for (c = 0; c < SB_KEYPAD_STABLE_COUNT; c++) {
            kp->hist[row][c] = raw;
        }
        kp->hist_pos[row] = 0;
        for (c = 0; c < SB_KEYPAD_COLS; c++) {
            uint8_t idx = key_index(row, c);
            kp->count[idx] = 0;
            kp->t_down[idx] = now;
            kp->state[idx] = col_bit(raw, c) ? ST_BLOCKED : ST_UP;
        }
    } else {
        sb_ms_t prev = kp->prev_scan[row];
        uint8_t pos = kp->hist_pos[row] % SB_KEYPAD_STABLE_COUNT;

        /* The history is updated first, so position_is_certain() sees
         * everything this very sample read. */
        kp->hist[row][pos] = raw;
        kp->hist_pos[row] = (uint8_t)((pos + 1u) % SB_KEYPAD_STABLE_COUNT);
        for (c = 0; c < SB_KEYPAD_COLS; c++) {
            scan_position(kp, row, c, col_bit(raw, c), prev, now);
        }
    }
    kp->prev_scan[row] = now;

    /* Auto-repeat for Clear. At most one repeat per tick; after a stall the
     * schedule restarts from now, so repeats never arrive in a burst. */
    if (kp->clear_index < SB_KEYPAD_KEYS && kp->state[kp->clear_index] == ST_DOWN &&
        now >= kp->repeat_next) {
        if (now - kp->repeat_next >= SB_KEYPAD_REPEAT_PERIOD_MS) {
            kp->repeat_next = now + SB_KEYPAD_REPEAT_PERIOD_MS;
        } else {
            kp->repeat_next += SB_KEYPAD_REPEAT_PERIOD_MS;
        }
        (void)emit(kp, SB_KEYPAD_EV_REPEAT, SB_KEY_CLEAR, now);
    }

    kp->row = (uint8_t)((row + 1u) % SB_KEYPAD_ROWS);
    return kp->row;
}

bool sb_keypad_pop(sb_keypad_t *kp, sb_keypad_event_t *ev)
{
    if (ev != NULL) {
        ev->type = SB_KEYPAD_EV_NONE;
        ev->key = SB_KEY_NONE;
        ev->at = 0;
    }
    if (kp == NULL || ev == NULL || kp->q_len == 0u) {
        return false;
    }
    *ev = kp->queue[kp->q_head % SB_KEYPAD_QUEUE_LEN];
    kp->q_head = (uint8_t)((kp->q_head + 1u) % SB_KEYPAD_QUEUE_LEN);
    kp->q_len--;
    return true;
}

sb_key_t sb_keypad_key_at(uint8_t row, uint8_t col)
{
    if (row >= SB_KEYPAD_ROWS || col >= SB_KEYPAD_COLS) {
        return SB_KEY_NONE;
    }
    return KEY_MAP[row][col];
}

static bool key_in_state(const sb_keypad_t *kp, sb_key_t key, uint8_t state)
{
    uint8_t idx;

    if (kp == NULL) {
        return false;
    }
    idx = index_of_key(key);
    return idx < SB_KEYPAD_KEYS && kp->state[idx] == state;
}

bool sb_keypad_is_down(const sb_keypad_t *kp, sb_key_t key)
{
    return key_in_state(kp, key, ST_DOWN);
}

bool sb_keypad_is_stuck(const sb_keypad_t *kp, sb_key_t key)
{
    return key_in_state(kp, key, ST_STUCK);
}

uint16_t sb_keypad_closed_mask(const sb_keypad_t *kp)
{
    uint16_t mask = 0;
    uint8_t r;

    if (kp == NULL) {
        return 0;
    }
    for (r = 0; r < SB_KEYPAD_ROWS; r++) {
        mask = (uint16_t)(mask | (uint16_t)((uint16_t)(kp->debounced[r] & COL_MASK)
                                            << (r * SB_KEYPAD_COLS)));
    }
    return mask;
}

uint32_t sb_keypad_dropped(const sb_keypad_t *kp)
{
    return kp != NULL ? kp->dropped : 0u;
}
