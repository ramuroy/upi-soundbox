/*
 * sb_amount.h - amount entry: key presses to whole paise, and formatting.
 *
 * Pure logic. No hardware, no allocation, no floating point.
 *
 * The entry is held as three small numbers, never as a parsed string:
 *   rupees       0 .. 999 999 999, at most SB_AMOUNT_MAX_INT_DIGITS digits
 *   has_dot      whether "." was typed
 *   frac         the digits typed after the point, at most two
 * So the value is rupees * 100 + paise <= 99 999 999 999 = SB_PAISE_HARD_MAX,
 * which fits sb_paise_t (uint64_t) with room to spare. Overflow cannot
 * happen whatever keys arrive, in whatever order.
 *
 * Rules:
 *   - At most two digits after the point. A third is refused.
 *   - A leading zero is replaced: "0" then "7" shows "7". "0" then "0"
 *     stays "0". "." on an empty entry gives "0.".
 *   - A digit that would take the value above the maximum is refused, so
 *     the entry line never shows an amount the shop cannot charge.
 *   - Clear removes the last character typed (backspace).
 *   - Enter accepts the amount only if min <= value <= max.
 *   - Cancel, Repeat and Menu are not amount keys: they change nothing.
 */
#ifndef SB_AMOUNT_H
#define SB_AMOUNT_H

#include "sb_key.h"
#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_AMOUNT_MAX_INT_DIGITS 9u

/* Buffer sizes, each including the terminating NUL. */
#define SB_AMOUNT_ENTRY_TEXT_SIZE 16u /* "99,99,99,999.99" */
#define SB_AMOUNT_FORMAT_SIZE 16u     /* "99,99,99,999.99" */

typedef struct {
    sb_paise_t min;      /* lowest amount Enter accepts, >= 1 */
    sb_paise_t max;      /* highest amount, <= SB_PAISE_HARD_MAX */
    uint32_t rupees;     /* digits before the point, as a number */
    uint8_t int_digits;  /* how many digits before the point are shown */
    uint8_t frac_digits; /* 0, 1 or 2 digits typed after the point */
    uint8_t frac;        /* those digits as a number: "5" -> 5, "05" -> 5 */
    bool has_dot;
} sb_amount_t;

/* What one key did. */
typedef enum {
    SB_AMOUNT_KEY_NONE = 0,         /* not an amount key, or nothing to do */
    SB_AMOUNT_KEY_EDITED,           /* the entry changed */
    SB_AMOUNT_KEY_REFUSED_HIGH,     /* digit refused: value would pass max */
    SB_AMOUNT_KEY_REFUSED_DECIMALS, /* a third digit after the point */
    SB_AMOUNT_KEY_REFUSED_DOT,      /* a second "." */
    SB_AMOUNT_KEY_ENTER_OK,         /* Enter: valid; read sb_amount_value() */
    SB_AMOUNT_KEY_ENTER_EMPTY,      /* Enter: nothing typed */
    SB_AMOUNT_KEY_ENTER_LOW,        /* Enter: below min (includes zero) */
    SB_AMOUNT_KEY_ENTER_HIGH        /* Enter: above max */
} sb_amount_key_result_t;

typedef enum {
    SB_AMOUNT_VALID = 0,
    SB_AMOUNT_EMPTY,
    SB_AMOUNT_TOO_LOW,
    SB_AMOUNT_TOO_HIGH
} sb_amount_status_t;

/*
 * Start with an empty entry and the given limits. Limits outside
 * 1 <= min <= max <= SB_PAISE_HARD_MAX are replaced by the protocol
 * defaults (SB_PAISE_DEFAULT_MIN, SB_PAISE_DEFAULT_MAX).
 */
void sb_amount_init(sb_amount_t *a, sb_paise_t min, sb_paise_t max);

/*
 * Change the limits (cfg.min and cfg.max from the server). Returns false and
 * keeps the old limits unless 1 <= min <= max <= SB_PAISE_HARD_MAX.
 * The entry is kept; if it is now out of range, Enter will say so.
 */
bool sb_amount_set_limits(sb_amount_t *a, sb_paise_t min, sb_paise_t max);

/* Empty the entry. Limits are kept. */
void sb_amount_reset(sb_amount_t *a);

/* Feed one key press. */
sb_amount_key_result_t sb_amount_key(sb_amount_t *a, sb_key_t key);

/* True when nothing has been typed. */
bool sb_amount_is_empty(const sb_amount_t *a);

/* The value typed so far, in paise. 0 for an empty entry. */
sb_paise_t sb_amount_value(const sb_amount_t *a);

/* Would Enter accept the entry now? */
sb_amount_status_t sb_amount_check(const sb_amount_t *a);

/*
 * The entry line exactly as typed: "", "0", "125", "125.", "125.5",
 * "125.50". With grouped = true the rupee digits get Indian grouping:
 * "1,25,000.5". Returns the length written (without the NUL). The output is
 * always terminated. A buffer smaller than SB_AMOUNT_ENTRY_TEXT_SIZE gives
 * an empty string and returns 0.
 */
size_t sb_amount_entry_text(const sb_amount_t *a, bool grouped, char *out, size_t cap);

/*
 * A final amount with Indian digit grouping and always two decimals:
 * 12550 -> "125.50", 12500050 -> "1,25,000.50", 0 -> "0.00".
 * Returns the length written. A buffer smaller than SB_AMOUNT_FORMAT_SIZE
 * or an amount above SB_PAISE_HARD_MAX gives an empty string and returns 0.
 */
size_t sb_amount_format(sb_paise_t paise, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* SB_AMOUNT_H */
