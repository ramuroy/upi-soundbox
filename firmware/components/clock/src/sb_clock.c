/* sb_clock.c - see sb_clock.h. */
#include "sb_clock.h"

void sb_clock_chain_add(sb_clock_chain_t *c, uint32_t flags, uint64_t not_before)
{
    c->flags |= flags;
    if ((flags & SB_CLOCK_CERT_FUTURE) != 0u && not_before > c->not_before) {
        c->not_before = not_before;
    }
}

uint64_t sb_clock_chain_time(const sb_clock_chain_t *c)
{
    return c->flags == SB_CLOCK_CERT_FUTURE ? c->not_before : 0u;
}

bool sb_clock_may_raise(uint64_t now, bool is_set, uint64_t not_before)
{
    return !is_set && not_before > now;
}

bool sb_clock_believes_ntp(uint64_t answer, uint64_t floor)
{
    return answer >= floor;
}

uint64_t sb_clock_unix(int year, int month, int day, int hour, int minute, int second)
{
    /* Years that begin in March: the leap day is the last day of its year. */
    int64_t y = month <= 2 ? year - 1 : year;
    int64_t m = month <= 2 ? month + 9 : month - 3;
    int64_t days = 365 * y + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + day - 1 - 719468;

    return (uint64_t)(days * 86400 + (int64_t)hour * 3600 + (int64_t)minute * 60 + second);
}
