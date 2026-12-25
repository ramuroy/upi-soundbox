/*
 * sb_amount.c - amount entry and formatting. See sb_amount.h for the rules.
 */
#include "sb_amount.h"

#include <string.h>

/* Rupees never exceed this: SB_AMOUNT_MAX_INT_DIGITS nines. */
#define MAX_RUPEES UINT32_C(999999999)

_Static_assert(SB_AMOUNT_MAX_INT_DIGITS == 9u, "MAX_RUPEES must match the digit limit");
_Static_assert((uint64_t)MAX_RUPEES * 100u + 99u == SB_PAISE_HARD_MAX,
               "the largest entry must equal SB_PAISE_HARD_MAX");

static bool limits_ok(sb_paise_t min, sb_paise_t max)
{
    return min >= 1u && min <= max && max <= SB_PAISE_HARD_MAX;
}

/* Paise for the given parts. Cannot overflow: rupees <= MAX_RUPEES. */
static sb_paise_t value_of(uint32_t rupees, uint8_t frac_digits, uint8_t frac)
{
    sb_paise_t paise = (sb_paise_t)rupees * 100u;

    if (frac_digits == 1u) {
        paise += (sb_paise_t)frac * 10u;
    } else if (frac_digits == 2u) {
        paise += (sb_paise_t)frac;
    }
    return paise;
}

void sb_amount_init(sb_amount_t *a, sb_paise_t min, sb_paise_t max)
{
    if (a == NULL) {
        return;
    }
    memset(a, 0, sizeof *a);
    if (limits_ok(min, max)) {
        a->min = min;
        a->max = max;
    } else {
        a->min = SB_PAISE_DEFAULT_MIN;
        a->max = SB_PAISE_DEFAULT_MAX;
    }
}

bool sb_amount_set_limits(sb_amount_t *a, sb_paise_t min, sb_paise_t max)
{
    if (a == NULL || !limits_ok(min, max)) {
        return false;
    }
    a->min = min;
    a->max = max;
    return true;
}

void sb_amount_reset(sb_amount_t *a)
{
    if (a == NULL) {
        return;
    }
    a->rupees = 0;
    a->int_digits = 0;
    a->frac_digits = 0;
    a->frac = 0;
    a->has_dot = false;
}

bool sb_amount_is_empty(const sb_amount_t *a)
{
    return a == NULL || (a->int_digits == 0u && !a->has_dot);
}

sb_paise_t sb_amount_value(const sb_amount_t *a)
{
    if (a == NULL) {
        return 0;
    }
    return value_of(a->rupees, a->frac_digits, a->frac);
}

sb_amount_status_t sb_amount_check(const sb_amount_t *a)
{
    sb_paise_t v;

    if (sb_amount_is_empty(a)) {
        return SB_AMOUNT_EMPTY;
    }
    v = sb_amount_value(a);
    if (v < a->min) {
        return SB_AMOUNT_TOO_LOW;
    }
    if (v > a->max) {
        return SB_AMOUNT_TOO_HIGH;
    }
    return SB_AMOUNT_VALID;
}

static sb_amount_key_result_t key_digit(sb_amount_t *a, uint8_t d)
{
    if (a->has_dot) {
        uint8_t frac;

        if (a->frac_digits >= 2u) {
            return SB_AMOUNT_KEY_REFUSED_DECIMALS;
        }
        /* frac is one digit (0..9) here, so frac * 10 + d <= 99. */
        frac = (a->frac_digits == 0u) ? d : (uint8_t)(a->frac * 10u + d);
        if (value_of(a->rupees, (uint8_t)(a->frac_digits + 1u), frac) > a->max) {
            return SB_AMOUNT_KEY_REFUSED_HIGH;
        }
        a->frac = frac;
        a->frac_digits++;
        return SB_AMOUNT_KEY_EDITED;
    }

    if (a->int_digits == 1u && a->rupees == 0u) {
        /* The entry is "0": a new digit replaces it. */
        if (d == 0u) {
            return SB_AMOUNT_KEY_NONE;
        }
        if (value_of(d, 0, 0) > a->max) {
            return SB_AMOUNT_KEY_REFUSED_HIGH;
        }
        a->rupees = d;
        return SB_AMOUNT_KEY_EDITED;
    }

    if (a->int_digits >= SB_AMOUNT_MAX_INT_DIGITS) {
        return SB_AMOUNT_KEY_REFUSED_HIGH;
    }
    {
        /* int_digits <= 8, so rupees <= 99 999 999 and this fits 32 bits. */
        uint32_t rupees = a->rupees * 10u + d;

        if (rupees > MAX_RUPEES || value_of(rupees, 0, 0) > a->max) {
            return SB_AMOUNT_KEY_REFUSED_HIGH;
        }
        a->rupees = rupees;
        a->int_digits++;
    }
    return SB_AMOUNT_KEY_EDITED;
}

static sb_amount_key_result_t key_dot(sb_amount_t *a)
{
    if (a->has_dot) {
        return SB_AMOUNT_KEY_REFUSED_DOT;
    }
    if (a->int_digits == 0u) {
        a->int_digits = 1; /* "." on an empty entry shows "0." */
        a->rupees = 0;
    }
    a->has_dot = true;
    return SB_AMOUNT_KEY_EDITED;
}

static sb_amount_key_result_t key_clear(sb_amount_t *a)
{
    if (a->frac_digits == 2u) {
        a->frac = (uint8_t)(a->frac / 10u);
        a->frac_digits = 1;
    } else if (a->frac_digits == 1u) {
        a->frac = 0;
        a->frac_digits = 0;
    } else if (a->has_dot) {
        a->has_dot = false;
    } else if (a->int_digits > 0u) {
        a->rupees /= 10u;
        a->int_digits--;
    } else {
        return SB_AMOUNT_KEY_NONE;
    }
    return SB_AMOUNT_KEY_EDITED;
}

sb_amount_key_result_t sb_amount_key(sb_amount_t *a, sb_key_t key)
{
    int digit;

    if (a == NULL) {
        return SB_AMOUNT_KEY_NONE;
    }
    digit = sb_key_digit(key);
    if (digit >= 0) {
        return key_digit(a, (uint8_t)digit);
    }
    switch (key) {
    case SB_KEY_DOT:
        return key_dot(a);
    case SB_KEY_CLEAR:
        return key_clear(a);
    case SB_KEY_ENTER:
        switch (sb_amount_check(a)) {
        case SB_AMOUNT_VALID:
            return SB_AMOUNT_KEY_ENTER_OK;
        case SB_AMOUNT_EMPTY:
            return SB_AMOUNT_KEY_ENTER_EMPTY;
        case SB_AMOUNT_TOO_LOW:
            return SB_AMOUNT_KEY_ENTER_LOW;
        case SB_AMOUNT_TOO_HIGH:
        default:
            return SB_AMOUNT_KEY_ENTER_HIGH;
        }
    default:
        return SB_AMOUNT_KEY_NONE;
    }
}

/*
 * Write the decimal digits of v into buf, most significant first, with
 * Indian grouping when asked: the last three digits form one group, and
 * every two digits above that form another ("12,34,56,789").
 * buf must hold at least 13 bytes: 9 digits and 3 commas, plus slack.
 * Returns the number of characters written. No terminator is added.
 */
static size_t put_rupees(uint32_t v, bool grouped, char *buf)
{
    char rev[16];
    size_t n = 0;
    size_t digits = 0;
    size_t i;

    do {
        if (grouped && (digits == 3u || (digits > 3u && (digits - 3u) % 2u == 0u))) {
            rev[n++] = ',';
        }
        rev[n++] = (char)('0' + (char)(v % 10u));
        digits++;
        v /= 10u;
    } while (v != 0u && n < sizeof rev - 1u);
    for (i = 0; i < n; i++) {
        buf[i] = rev[n - 1u - i];
    }
    return n;
}

size_t sb_amount_entry_text(const sb_amount_t *a, bool grouped, char *out, size_t cap)
{
    size_t n = 0;

    if (out == NULL || cap == 0u) {
        return 0;
    }
    out[0] = '\0';
    if (a == NULL || cap < SB_AMOUNT_ENTRY_TEXT_SIZE || sb_amount_is_empty(a)) {
        return 0;
    }
    /* Longest output: 12 for the rupees, ".", two digits, NUL = 16. */
    n = put_rupees(a->rupees, grouped, out);
    if (a->has_dot) {
        out[n++] = '.';
        if (a->frac_digits == 1u) {
            out[n++] = (char)('0' + (char)(a->frac % 10u));
        } else if (a->frac_digits == 2u) {
            out[n++] = (char)('0' + (char)((a->frac / 10u) % 10u));
            out[n++] = (char)('0' + (char)(a->frac % 10u));
        }
    }
    out[n] = '\0';
    return n;
}

size_t sb_amount_format(sb_paise_t paise, char *out, size_t cap)
{
    size_t n;
    uint32_t rupees;
    uint32_t p;

    if (out == NULL || cap == 0u) {
        return 0;
    }
    out[0] = '\0';
    if (cap < SB_AMOUNT_FORMAT_SIZE || paise > SB_PAISE_HARD_MAX) {
        return 0;
    }
    rupees = (uint32_t)(paise / 100u); /* <= 999 999 999 */
    p = (uint32_t)(paise % 100u);
    n = put_rupees(rupees, true, out);
    out[n++] = '.';
    out[n++] = (char)('0' + (char)(p / 10u));
    out[n++] = (char)('0' + (char)(p % 10u));
    out[n] = '\0';
    return n;
}
