/*
 * test_amount.c - amount entry and formatting.
 *
 * Besides fixed cases, the component is run against a second, independent
 * model written here that works on the text of the entry line (the
 * component works on numbers). Every key in every kind of entry state, and
 * long random key sequences, must give the same text, value and result.
 */
#include "sb_amount.h"
#include "sb_test.h"

#include <stdlib.h>

/* ---- helpers -------------------------------------------------------- */

static sb_key_t key_of(char c)
{
    switch (c) {
    case '.': return SB_KEY_DOT;
    case '<': return SB_KEY_CLEAR;
    case 'E': return SB_KEY_ENTER;
    case 'X': return SB_KEY_CANCEL;
    case 'R': return SB_KEY_REPEAT;
    case 'M': return SB_KEY_MENU;
    default:
        if (c >= '0' && c <= '9') {
            return (sb_key_t)((int)SB_KEY_0 + (c - '0'));
        }
        return SB_KEY_NONE;
    }
}

/* Type a string of keys; returns the result of the last one. */
static sb_amount_key_result_t type(sb_amount_t *a, const char *keys)
{
    sb_amount_key_result_t r = SB_AMOUNT_KEY_NONE;

    for (; *keys != '\0'; keys++) {
        r = sb_amount_key(a, key_of(*keys));
    }
    return r;
}

static const char *text(const sb_amount_t *a)
{
    static char buf[SB_AMOUNT_ENTRY_TEXT_SIZE];

    sb_amount_entry_text(a, false, buf, sizeof buf);
    return buf;
}

static const char *gtext(const sb_amount_t *a)
{
    static char buf[SB_AMOUNT_ENTRY_TEXT_SIZE];

    sb_amount_entry_text(a, true, buf, sizeof buf);
    return buf;
}

static const char *fmt(sb_paise_t p)
{
    static char buf[SB_AMOUNT_FORMAT_SIZE];

    sb_amount_format(p, buf, sizeof buf);
    return buf;
}

/* ---- the independent text model ------------------------------------- */

typedef struct {
    char s[32];
    uint64_t min, max;
} model_t;

static uint64_t model_value_of(const char *s)
{
    uint64_t rupees = 0;
    uint64_t paise = 0;
    const char *dot = strchr(s, '.');
    const char *p;

    for (p = s; *p != '\0' && *p != '.'; p++) {
        rupees = rupees * 10u + (uint64_t)(*p - '0');
    }
    if (dot != NULL) {
        size_t nfrac = strlen(dot + 1);
        if (nfrac >= 1) {
            paise += (uint64_t)(dot[1] - '0') * 10u;
        }
        if (nfrac >= 2) {
            paise += (uint64_t)(dot[2] - '0');
        }
    }
    return rupees * 100u + paise;
}

static sb_amount_key_result_t model_key(model_t *m, sb_key_t key)
{
    size_t n = strlen(m->s);
    const char *dot = strchr(m->s, '.');
    int d = sb_key_digit(key);
    char next[40];

    if (d >= 0) {
        if (dot != NULL) {
            if (strlen(dot + 1) >= 2) {
                return SB_AMOUNT_KEY_REFUSED_DECIMALS;
            }
            snprintf(next, sizeof next, "%s%d", m->s, d);
        } else if (strcmp(m->s, "0") == 0) {
            if (d == 0) {
                return SB_AMOUNT_KEY_NONE;
            }
            snprintf(next, sizeof next, "%d", d);
        } else {
            if (n >= 9) {
                return SB_AMOUNT_KEY_REFUSED_HIGH;
            }
            snprintf(next, sizeof next, "%s%d", m->s, d);
        }
        if (model_value_of(next) > m->max) {
            return SB_AMOUNT_KEY_REFUSED_HIGH;
        }
        strcpy(m->s, next);
        return SB_AMOUNT_KEY_EDITED;
    }
    switch (key) {
    case SB_KEY_DOT:
        if (dot != NULL) {
            return SB_AMOUNT_KEY_REFUSED_DOT;
        }
        strcat(m->s, n == 0 ? "0." : ".");
        return SB_AMOUNT_KEY_EDITED;
    case SB_KEY_CLEAR:
        if (n == 0) {
            return SB_AMOUNT_KEY_NONE;
        }
        m->s[n - 1] = '\0';
        return SB_AMOUNT_KEY_EDITED;
    case SB_KEY_ENTER:
        if (n == 0) {
            return SB_AMOUNT_KEY_ENTER_EMPTY;
        }
        if (model_value_of(m->s) < m->min) {
            return SB_AMOUNT_KEY_ENTER_LOW;
        }
        if (model_value_of(m->s) > m->max) {
            return SB_AMOUNT_KEY_ENTER_HIGH;
        }
        return SB_AMOUNT_KEY_ENTER_OK;
    default:
        return SB_AMOUNT_KEY_NONE;
    }
}

static const sb_key_t ALL_KEYS[16] = {
    SB_KEY_0, SB_KEY_1, SB_KEY_2, SB_KEY_3, SB_KEY_4, SB_KEY_5, SB_KEY_6, SB_KEY_7,
    SB_KEY_8, SB_KEY_9, SB_KEY_DOT, SB_KEY_CLEAR, SB_KEY_ENTER, SB_KEY_CANCEL,
    SB_KEY_REPEAT, SB_KEY_MENU
};

/* ---- tests ---------------------------------------------------------- */

SB_TEST(starts_empty_with_limits)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK(sb_amount_is_empty(&a));
    SB_CHECK_EQ_U(sb_amount_value(&a), 0);
    SB_CHECK_STR(text(&a), "");
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_EMPTY);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_ENTER), SB_AMOUNT_KEY_ENTER_EMPTY);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_CLEAR), SB_AMOUNT_KEY_NONE);
}

SB_TEST(bad_limits_fall_back_to_protocol_defaults)
{
    sb_amount_t a;

    sb_amount_init(&a, 0, 10);
    SB_CHECK_EQ_U(a.min, 100);
    SB_CHECK_EQ_U(a.max, 10000000);
    sb_amount_init(&a, 500, 100);
    SB_CHECK_EQ_U(a.min, 100);
    sb_amount_init(&a, 1, SB_PAISE_HARD_MAX + 1u);
    SB_CHECK_EQ_U(a.max, 10000000);
    sb_amount_init(&a, 1, SB_PAISE_HARD_MAX);
    SB_CHECK_EQ_U(a.max, SB_PAISE_HARD_MAX);

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK(!sb_amount_set_limits(&a, 0, 100));
    SB_CHECK(!sb_amount_set_limits(&a, 200, 100));
    SB_CHECK(!sb_amount_set_limits(&a, 1, SB_PAISE_HARD_MAX + 1u));
    SB_CHECK(!sb_amount_set_limits(NULL, 1, 2));
    SB_CHECK_EQ_U(a.min, 100);
    SB_CHECK_EQ_U(a.max, 10000000);
    SB_CHECK(sb_amount_set_limits(&a, 1, 5));
    SB_CHECK_EQ_U(a.min, 1);
    SB_CHECK_EQ_U(a.max, 5);
}

SB_TEST(boundary_zero)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "0"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_STR(text(&a), "0");
    SB_CHECK(!sb_amount_is_empty(&a));
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_LOW);
    SB_CHECK_EQ_I(type(&a, ".00E"), SB_AMOUNT_KEY_ENTER_LOW);
    SB_CHECK_STR(text(&a), "0.00");
    SB_CHECK_EQ_U(sb_amount_value(&a), 0);
    /* Zero is refused even when the shop's minimum is the lowest allowed. */
    SB_CHECK(sb_amount_set_limits(&a, 1, 10000000));
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_LOW);
}

SB_TEST(boundary_just_below_min)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "0.99E"), SB_AMOUNT_KEY_ENTER_LOW);
    SB_CHECK_EQ_U(sb_amount_value(&a), 99);
    SB_CHECK_STR(text(&a), "0.99");
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_TOO_LOW);
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, ".99E"), SB_AMOUNT_KEY_ENTER_LOW);
    SB_CHECK_STR(text(&a), "0.99");
}

SB_TEST(boundary_min)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "1.00E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 100);
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "1E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 100);
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "1.E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 100);
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "1.0E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 100);
}

SB_TEST(boundary_max)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "100000E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 10000000);
    SB_CHECK_EQ_I(type(&a, ".00E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 10000000);
    SB_CHECK_STR(text(&a), "100000.00");
    SB_CHECK_STR(gtext(&a), "1,00,000.00");
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "99999.99E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 9999999);
}

SB_TEST(boundary_one_paisa_above_max)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "100000.0"), SB_AMOUNT_KEY_EDITED);
    /* The digit that would make 100000.01 is refused. */
    SB_CHECK_EQ_I(type(&a, "1"), SB_AMOUNT_KEY_REFUSED_HIGH);
    SB_CHECK_STR(text(&a), "100000.0");
    SB_CHECK_EQ_U(sb_amount_value(&a), 10000000);
    SB_CHECK_EQ_I(type(&a, "0"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_OK);

    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "100000.1"), SB_AMOUNT_KEY_REFUSED_HIGH);
    SB_CHECK_STR(text(&a), "100000.");
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "100001"), SB_AMOUNT_KEY_REFUSED_HIGH);
    SB_CHECK_STR(text(&a), "10000");
    sb_amount_reset(&a);
    SB_CHECK_EQ_I(type(&a, "1000000"), SB_AMOUNT_KEY_REFUSED_HIGH);
    SB_CHECK_STR(text(&a), "100000");
    SB_CHECK_EQ_U(sb_amount_value(&a), 10000000);
}

SB_TEST(max_lowered_after_typing_is_caught_at_enter)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    type(&a, "5000");
    SB_CHECK(sb_amount_set_limits(&a, 100, 200000));
    SB_CHECK_STR(text(&a), "5000");
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_TOO_HIGH);
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_HIGH);
    SB_CHECK_EQ_I(type(&a, "<E"), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_EQ_U(sb_amount_value(&a), 50000);

    /* To the paisa: one paisa over the new maximum is too high, the
     * maximum itself is not. */
    sb_amount_init(&a, 100, 10000000);
    type(&a, "100.01");
    SB_CHECK(sb_amount_set_limits(&a, 100, 10000));
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_TOO_HIGH);
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_HIGH);
    SB_CHECK(sb_amount_set_limits(&a, 100, 10001));
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_VALID);
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_OK);
    /* And one paisa under a raised minimum is too low. */
    SB_CHECK(sb_amount_set_limits(&a, 10002, 20000));
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_TOO_LOW);
    SB_CHECK(sb_amount_set_limits(&a, 10001, 20000));
    SB_CHECK_EQ_I(sb_amount_check(&a), SB_AMOUNT_VALID);
}

SB_TEST(leading_zeros)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "0"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_EQ_I(type(&a, "0"), SB_AMOUNT_KEY_NONE);
    SB_CHECK_STR(text(&a), "0");
    SB_CHECK_EQ_I(type(&a, "7"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_STR(text(&a), "7");
    sb_amount_reset(&a);
    type(&a, "000125");
    SB_CHECK_STR(text(&a), "125");
    SB_CHECK_EQ_U(sb_amount_value(&a), 12500);
    sb_amount_reset(&a);
    type(&a, "00.05");
    SB_CHECK_STR(text(&a), "0.05");
    SB_CHECK_EQ_U(sb_amount_value(&a), 5);
    sb_amount_reset(&a);
    type(&a, "10");
    SB_CHECK_STR(text(&a), "10");
    type(&a, "<0");
    SB_CHECK_STR(text(&a), "10");
}

SB_TEST(decimals)
{
    sb_amount_t a;

    sb_amount_init(&a, 100, 10000000);
    SB_CHECK_EQ_I(type(&a, "125.5"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_EQ_U(sb_amount_value(&a), 12550);
    SB_CHECK_STR(text(&a), "125.5");
    SB_CHECK_EQ_I(type(&a, "0"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_STR(text(&a), "125.50");
    SB_CHECK_EQ_U(sb_amount_value(&a), 12550);
    SB_CHECK_EQ_I(type(&a, "9"), SB_AMOUNT_KEY_REFUSED_DECIMALS);
    SB_CHECK_STR(text(&a), "125.50");
    SB_CHECK_EQ_I(type(&a, "."), SB_AMOUNT_KEY_REFUSED_DOT);
    SB_CHECK_STR(text(&a), "125.50");
    sb_amount_reset(&a);
    type(&a, "3.07");
    SB_CHECK_EQ_U(sb_amount_value(&a), 307);
    SB_CHECK_STR(text(&a), "3.07");
    sb_amount_reset(&a);
    type(&a, "3.70");
    SB_CHECK_EQ_U(sb_amount_value(&a), 370);
    sb_amount_reset(&a);
    type(&a, "3.");
    SB_CHECK_EQ_U(sb_amount_value(&a), 300);
    SB_CHECK_STR(text(&a), "3.");
}

SB_TEST(clear_is_backspace_all_the_way_down)
{
    sb_amount_t a;
    static const char *const steps[] = { "12.3", "12.", "12", "1", "" };
    size_t i;

    sb_amount_init(&a, 100, 10000000);
    type(&a, "12.34");
    for (i = 0; i < sizeof steps / sizeof steps[0]; i++) {
        SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_CLEAR), SB_AMOUNT_KEY_EDITED);
        SB_CHECK_STR(text(&a), steps[i]);
    }
    SB_CHECK(sb_amount_is_empty(&a));
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_CLEAR), SB_AMOUNT_KEY_NONE);
    /* "0." backs up to "0" and then to empty. */
    type(&a, ".");
    SB_CHECK_STR(text(&a), "0.");
    type(&a, "<");
    SB_CHECK_STR(text(&a), "0");
    type(&a, "<");
    SB_CHECK_STR(text(&a), "");
    /* After backspacing a decimal the point can be typed again. */
    type(&a, "5.2<<.25");
    SB_CHECK_STR(text(&a), "5.25");
    SB_CHECK_EQ_U(sb_amount_value(&a), 525);
}

SB_TEST(non_amount_keys_change_nothing)
{
    sb_amount_t a;
    sb_amount_t before;

    sb_amount_init(&a, 100, 10000000);
    type(&a, "42.5");
    before = a;
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_CANCEL), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_REPEAT), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_MENU), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_NONE), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_COUNT), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, (sb_key_t)99), SB_AMOUNT_KEY_NONE);
    SB_CHECK_EQ_I(sb_amount_key(&a, (sb_key_t)-1), SB_AMOUNT_KEY_NONE);
    SB_CHECK_MEM(&a, &before, sizeof a);
    /* Enter never changes the entry either. */
    SB_CHECK_EQ_I(sb_amount_key(&a, SB_KEY_ENTER), SB_AMOUNT_KEY_ENTER_OK);
    SB_CHECK_MEM(&a, &before, sizeof a);
    SB_CHECK_EQ_I(sb_amount_key(NULL, SB_KEY_1), SB_AMOUNT_KEY_NONE);
}

SB_TEST(hard_maximum_cannot_be_passed)
{
    sb_amount_t a;
    int i;

    sb_amount_init(&a, 1, SB_PAISE_HARD_MAX);
    SB_CHECK_EQ_I(type(&a, "999999999"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_EQ_I(type(&a, "9"), SB_AMOUNT_KEY_REFUSED_HIGH);
    SB_CHECK_EQ_I(type(&a, ".99"), SB_AMOUNT_KEY_EDITED);
    SB_CHECK_EQ_U(sb_amount_value(&a), SB_PAISE_HARD_MAX);
    SB_CHECK_STR(text(&a), "999999999.99");
    SB_CHECK_STR(gtext(&a), "99,99,99,999.99");
    SB_CHECK_EQ_I(type(&a, "E"), SB_AMOUNT_KEY_ENTER_OK);
    /* Hammering digits can never push the value past the hard maximum. */
    for (i = 0; i < 1000; i++) {
        sb_amount_key(&a, SB_KEY_9);
        SB_CHECK(sb_amount_value(&a) <= SB_PAISE_HARD_MAX);
    }
    SB_CHECK_EQ_U(sb_amount_value(&a), SB_PAISE_HARD_MAX);
}

/* Every one of the 16 keys, pressed in every kind of entry state. */
SB_TEST(every_key_in_every_state_matches_the_model)
{
    static const char *const states[] = {
        "", "0", "5", "50", "12345", "100000", "99999", "0.", "5.", "5.0", "5.2", "5.25",
        "0.0", "0.00", "0.05", "100000.", "100000.0", "100000.00", "99999.9", "99999.99",
        "10000", "1", "9"
    };
    static const struct { uint64_t min, max; } limits[] = {
        { 100, 10000000 }, { 1, SB_PAISE_HARD_MAX }, { 100, 100 }, { 5000, 5005 }, { 1, 99 }
    };
    size_t li, si, ki;

    for (li = 0; li < sizeof limits / sizeof limits[0]; li++) {
        for (si = 0; si < sizeof states / sizeof states[0]; si++) {
            for (ki = 0; ki < 16; ki++) {
                sb_amount_t a;
                model_t m;
                const char *p;
                sb_amount_key_result_t ra, rm;
                int reachable = 1;

                sb_amount_init(&a, limits[li].min, limits[li].max);
                m.s[0] = '\0';
                m.min = limits[li].min;
                m.max = limits[li].max;
                for (p = states[si]; *p != '\0'; p++) {
                    ra = sb_amount_key(&a, key_of(*p));
                    rm = model_key(&m, key_of(*p));
                    if (ra != rm) {
                        reachable = -1;
                    }
                }
                SB_CHECK(reachable == 1);
                ra = sb_amount_key(&a, ALL_KEYS[ki]);
                rm = model_key(&m, ALL_KEYS[ki]);
                SB_CHECK_EQ_I(ra, rm);
                SB_CHECK_STR(text(&a), m.s);
                SB_CHECK_EQ_U(sb_amount_value(&a), model_value_of(m.s));
                SB_CHECK(sb_amount_value(&a) <= limits[li].max);
            }
        }
    }
}

/* Long random key sequences against the model. Fixed seed: repeatable. */
SB_TEST(random_key_sequences_match_the_model)
{
    static const struct { uint64_t min, max; } limits[] = {
        { 100, 10000000 }, { 1, SB_PAISE_HARD_MAX }, { 100, 123456 }, { 250, 99999999 }
    };
    size_t li;
    unsigned long steps = 0;

    srand(20261225u);
    for (li = 0; li < sizeof limits / sizeof limits[0]; li++) {
        sb_amount_t a;
        model_t m;
        int i;

        sb_amount_init(&a, limits[li].min, limits[li].max);
        m.s[0] = '\0';
        m.min = limits[li].min;
        m.max = limits[li].max;
        for (i = 0; i < 100000; i++) {
            int r = rand() % 100;
            sb_key_t k;
            sb_amount_key_result_t ra, rm;

            if (r < 60) {
                k = (sb_key_t)((int)SB_KEY_0 + rand() % 10);
            } else if (r < 72) {
                k = SB_KEY_DOT;
            } else if (r < 92) {
                k = SB_KEY_CLEAR;
            } else {
                k = ALL_KEYS[rand() % 16];
            }
            ra = sb_amount_key(&a, k);
            rm = model_key(&m, k);
            if (ra != rm || strcmp(text(&a), m.s) != 0 ||
                sb_amount_value(&a) != model_value_of(m.s) ||
                sb_amount_value(&a) > limits[li].max) {
                SB_CHECK_EQ_I(ra, rm);
                SB_CHECK_STR(text(&a), m.s);
                SB_CHECK_EQ_U(sb_amount_value(&a), model_value_of(m.s));
                SB_CHECK(sb_amount_value(&a) <= limits[li].max);
                return;
            }
            steps++;
            if (ra == SB_AMOUNT_KEY_ENTER_OK) {
                SB_CHECK(sb_amount_value(&a) >= limits[li].min);
                sb_amount_reset(&a);
                m.s[0] = '\0';
            }
        }
    }
    SB_CHECK_EQ_U(steps, 400000);
}

SB_TEST(format_fixed_cases)
{
    SB_CHECK_STR(fmt(0), "0.00");
    SB_CHECK_STR(fmt(5), "0.05");
    SB_CHECK_STR(fmt(50), "0.50");
    SB_CHECK_STR(fmt(99), "0.99");
    SB_CHECK_STR(fmt(100), "1.00");
    SB_CHECK_STR(fmt(12550), "125.50");
    SB_CHECK_STR(fmt(99999), "999.99");
    SB_CHECK_STR(fmt(100000), "1,000.00");
    SB_CHECK_STR(fmt(999999), "9,999.99");
    SB_CHECK_STR(fmt(1000000), "10,000.00");
    SB_CHECK_STR(fmt(9999999), "99,999.99");
    SB_CHECK_STR(fmt(10000000), "1,00,000.00");
    SB_CHECK_STR(fmt(12500050), "1,25,000.50");
    SB_CHECK_STR(fmt(99999999), "9,99,999.99");
    SB_CHECK_STR(fmt(100000000), "10,00,000.00");
    SB_CHECK_STR(fmt(1000000000), "1,00,00,000.00");
    SB_CHECK_STR(fmt(12345678901), "12,34,56,789.01");
    SB_CHECK_STR(fmt(SB_PAISE_HARD_MAX), "99,99,99,999.99");
}

SB_TEST(format_refuses_bad_input)
{
    char buf[SB_AMOUNT_FORMAT_SIZE + 4];

    memset(buf, 'x', sizeof buf);
    SB_CHECK_EQ_U(sb_amount_format(SB_PAISE_HARD_MAX + 1u, buf, sizeof buf), 0);
    SB_CHECK_STR(buf, "");
    SB_CHECK_EQ_U(sb_amount_format(UINT64_MAX, buf, sizeof buf), 0);
    memset(buf, 'x', sizeof buf);
    SB_CHECK_EQ_U(sb_amount_format(12550, buf, SB_AMOUNT_FORMAT_SIZE - 1u), 0);
    SB_CHECK_EQ_U((unsigned char)buf[0], 0);
    SB_CHECK_EQ_U((unsigned char)buf[1], 'x'); /* nothing written past the terminator */
    SB_CHECK_EQ_U(sb_amount_format(12550, buf, 0), 0);
    SB_CHECK_EQ_U(sb_amount_format(12550, NULL, 16), 0);
    SB_CHECK_EQ_U(sb_amount_format(12550, buf, SB_AMOUNT_FORMAT_SIZE), 6);
    SB_CHECK_STR(buf, "125.50");
    /* The longest output fills the buffer exactly and no more. */
    memset(buf, 'x', sizeof buf);
    SB_CHECK_EQ_U(sb_amount_format(SB_PAISE_HARD_MAX, buf, SB_AMOUNT_FORMAT_SIZE), 15);
    SB_CHECK_EQ_U((unsigned char)buf[15], 0);
    SB_CHECK_EQ_U((unsigned char)buf[16], 'x');
}

SB_TEST(entry_text_refuses_small_buffers)
{
    sb_amount_t a;
    char buf[SB_AMOUNT_ENTRY_TEXT_SIZE + 4];

    sb_amount_init(&a, 1, SB_PAISE_HARD_MAX);
    type(&a, "999999999.99");
    memset(buf, 'x', sizeof buf);
    SB_CHECK_EQ_U(sb_amount_entry_text(&a, true, buf, SB_AMOUNT_ENTRY_TEXT_SIZE - 1u), 0);
    SB_CHECK_EQ_U((unsigned char)buf[0], 0);
    SB_CHECK_EQ_U((unsigned char)buf[1], 'x');
    SB_CHECK_EQ_U(sb_amount_entry_text(&a, true, buf, 0), 0);
    SB_CHECK_EQ_U(sb_amount_entry_text(&a, true, NULL, 16), 0);
    SB_CHECK_EQ_U(sb_amount_entry_text(NULL, true, buf, sizeof buf), 0);
    memset(buf, 'x', sizeof buf);
    SB_CHECK_EQ_U(sb_amount_entry_text(&a, true, buf, SB_AMOUNT_ENTRY_TEXT_SIZE), 15);
    SB_CHECK_STR(buf, "99,99,99,999.99");
    SB_CHECK_EQ_U((unsigned char)buf[16], 'x');
    SB_CHECK_EQ_U(sb_amount_entry_text(&a, false, buf, SB_AMOUNT_ENTRY_TEXT_SIZE), 12);
    SB_CHECK_STR(buf, "999999999.99");
}

SB_TEST(grouped_entry_text)
{
    sb_amount_t a;

    sb_amount_init(&a, 1, SB_PAISE_HARD_MAX);
    type(&a, "1");
    SB_CHECK_STR(gtext(&a), "1");
    type(&a, "25");
    SB_CHECK_STR(gtext(&a), "125");
    type(&a, "0");
    SB_CHECK_STR(gtext(&a), "1,250");
    type(&a, "00");
    SB_CHECK_STR(gtext(&a), "1,25,000");
    type(&a, ".");
    SB_CHECK_STR(gtext(&a), "1,25,000.");
    type(&a, "5");
    SB_CHECK_STR(gtext(&a), "1,25,000.5");
    type(&a, "0");
    SB_CHECK_STR(gtext(&a), "1,25,000.50");
    SB_CHECK_STR(text(&a), "125000.50");
}

/* Reference grouping built a different way: from the plain digit string. */
static void ref_format(uint64_t paise, char *out)
{
    char digits[24];
    int n = snprintf(digits, sizeof digits, "%llu", (unsigned long long)(paise / 100u));
    int i;
    size_t o = 0;

    for (i = 0; i < n; i++) {
        int after = n - i - 1; /* digits still to write after this one */
        out[o++] = digits[i];
        if (after >= 3 && (after - 3) % 2 == 0) {
            out[o++] = ',';
        }
    }
    snprintf(out + o, 4, ".%02u", (unsigned)(paise % 100u));
}

SB_TEST(format_matches_reference_over_ranges)
{
    char want[32];
    uint64_t p;
    unsigned long n = 0;
    int bad = 0;

    /* Every amount from 0 to Rs 1,00,000.00 ... */
    for (p = 0; p <= 10000000u && bad == 0; p++) {
        ref_format(p, want);
        if (strcmp(fmt(p), want) != 0) {
            SB_CHECK_STR(fmt(p), want);
            bad = 1;
        }
        n++;
    }
    /* ... and a sparse sweep to the hard maximum (a prime step). */
    for (p = 10000001u; p <= SB_PAISE_HARD_MAX && bad == 0; p += 9973u * 1009u) {
        ref_format(p, want);
        if (strcmp(fmt(p), want) != 0) {
            SB_CHECK_STR(fmt(p), want);
            bad = 1;
        }
        n++;
    }
    SB_CHECK_EQ_I(bad, 0);
    SB_CHECK(n > 10000000u);
}

/* What is typed, formatted, reads back as the same number. */
SB_TEST(typed_amount_formats_to_itself)
{
    sb_amount_t a;
    uint64_t p;

    for (p = 100; p <= 10000000u; p += 37u) {
        char keys[32];
        snprintf(keys, sizeof keys, "%llu.%02u", (unsigned long long)(p / 100u),
                 (unsigned)(p % 100u));
        sb_amount_init(&a, 100, 10000000);
        type(&a, keys);
        if (sb_amount_value(&a) != p || strcmp(text(&a), keys) != 0 ||
            sb_amount_key(&a, SB_KEY_ENTER) != SB_AMOUNT_KEY_ENTER_OK) {
            SB_CHECK_EQ_U(sb_amount_value(&a), p);
            SB_CHECK_STR(text(&a), keys);
            return;
        }
    }
    SB_CHECK(1);
}

int main(void)
{
    sb_test_begin("amount");
    SB_RUN(starts_empty_with_limits);
    SB_RUN(bad_limits_fall_back_to_protocol_defaults);
    SB_RUN(boundary_zero);
    SB_RUN(boundary_just_below_min);
    SB_RUN(boundary_min);
    SB_RUN(boundary_max);
    SB_RUN(boundary_one_paisa_above_max);
    SB_RUN(max_lowered_after_typing_is_caught_at_enter);
    SB_RUN(leading_zeros);
    SB_RUN(decimals);
    SB_RUN(clear_is_backspace_all_the_way_down);
    SB_RUN(non_amount_keys_change_nothing);
    SB_RUN(hard_maximum_cannot_be_passed);
    SB_RUN(every_key_in_every_state_matches_the_model);
    SB_RUN(random_key_sequences_match_the_model);
    SB_RUN(format_fixed_cases);
    SB_RUN(format_refuses_bad_input);
    SB_RUN(entry_text_refuses_small_buffers);
    SB_RUN(grouped_entry_text);
    SB_RUN(format_matches_reference_over_ranges);
    SB_RUN(typed_amount_formats_to_itself);
    return sb_test_end();
}
