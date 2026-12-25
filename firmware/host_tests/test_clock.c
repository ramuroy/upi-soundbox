/* test_clock.c - which time to believe (sb_clock.h), finding 18. */
#define _DEFAULT_SOURCE /* timegm */
#include "sb_clock.h"
#include "sb_test.h"

#include <time.h>

#define DAY UINT64_C(86400)
#define FLOOR UINT64_C(1798156800) /* 25 December 2026 */
#define FUTURE SB_CLOCK_CERT_FUTURE
#define EXPIRED 0x01u
#define WRONG_NAME 0x04u
#define NOT_TRUSTED 0x08u

SB_TEST(unix_time_of_a_date)
{
    static const struct { int y, m, d; uint64_t want; } c[] = {
        { 1970, 1, 1, 0 },          { 1970, 12, 31, 364 * DAY }, { 2000, 2, 29, 951782400 },
        { 2000, 3, 1, 951868800 },  { 2026, 12, 25, FLOOR },     { 2100, 3, 1, 4107542400 },
    };
    unsigned i;
    int y, m, d;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        SB_CHECK_EQ_U(sb_clock_unix(c[i].y, c[i].m, c[i].d, 0, 0, 0), c[i].want);
    }
    SB_CHECK_EQ_U(sb_clock_unix(2026, 12, 25, 23, 59, 58), FLOOR + DAY - 2u);
    /* Against the C library, every day from 1970 to 2110. */
    for (y = 1970; y <= 2110; y++) {
        for (m = 1; m <= 12; m++) {
            for (d = 1; d <= 28; d++) {
                struct tm t = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = 5 };

                if (sb_clock_unix(y, m, d, 5, 0, 0) != (uint64_t)timegm(&t)) {
                    SB_FAIL("another day than timegm");
                    return;
                }
            }
        }
    }
}

static uint64_t chain(const uint32_t flags[], const uint64_t from[], unsigned n)
{
    sb_clock_chain_t c;
    unsigned i;

    memset(&c, 0, sizeof c);
    for (i = 0; i < n; i++) {
        sb_clock_chain_add(&c, flags[i], from[i]);
    }
    return sb_clock_chain_time(&c);
}

/* The date of a certificate counts only if nothing else is wrong with the
 * whole chain: otherwise anyone could make one and set the clock. */
SB_TEST(only_a_chain_that_is_right_in_all_else_tells_the_time)
{
    static const uint32_t other[] = { EXPIRED, WRONG_NAME, NOT_TRUSTED, 0x02u, 0x4000u };
    const uint64_t from[3] = { FLOOR - 900u * DAY, FLOOR + DAY, FLOOR + 5u * DAY };
    unsigned i;
    unsigned at;

    SB_CHECK_EQ_U(chain((const uint32_t[]){ 0, 0, FUTURE }, from, 3), FLOOR + 5u * DAY);
    SB_CHECK_EQ_U(chain((const uint32_t[]){ 0, FUTURE, 0 }, from, 3), FLOOR + DAY);
    SB_CHECK_EQ_U(chain((const uint32_t[]){ 0, FUTURE, FUTURE }, from, 3), FLOOR + 5u * DAY);
    SB_CHECK_EQ_U(chain((const uint32_t[]){ 0, 0, 0 }, from, 3), 0);
    for (i = 0; i < sizeof other / sizeof other[0]; i++) {
        for (at = 0; at < 3u; at++) {
            uint32_t flags[3] = { 0, 0, FUTURE };

            flags[at] |= other[i];
            SB_CHECK_EQ_U(chain(flags, from, 3), 0);
        }
    }
}

SB_TEST(the_clock_only_moves_up_and_only_while_nobody_told_the_time)
{
    SB_CHECK(sb_clock_may_raise(FLOOR, false, FLOOR + DAY));
    SB_CHECK(!sb_clock_may_raise(FLOOR, false, FLOOR));
    SB_CHECK(!sb_clock_may_raise(FLOOR, false, FLOOR - DAY));
    SB_CHECK(!sb_clock_may_raise(FLOOR, false, 0));
    SB_CHECK(!sb_clock_may_raise(FLOOR, true, FLOOR + DAY)); /* NTP or the backend did */
}

SB_TEST(ntp_cannot_turn_the_clock_back)
{
    SB_CHECK(sb_clock_believes_ntp(FLOOR, FLOOR));
    SB_CHECK(sb_clock_believes_ntp(FLOOR + 400u * DAY, FLOOR));
    SB_CHECK(!sb_clock_believes_ntp(FLOOR - 1u, FLOOR));
    SB_CHECK(!sb_clock_believes_ntp(0, FLOOR));
}

int main(void)
{
    sb_test_begin("clock (which time to believe)");
    SB_RUN(unix_time_of_a_date);
    SB_RUN(only_a_chain_that_is_right_in_all_else_tells_the_time);
    SB_RUN(the_clock_only_moves_up_and_only_while_nobody_told_the_time);
    SB_RUN(ntp_cannot_turn_the_clock_back);
    return sb_test_end();
}
