/*
 * sb_clock.h - which time to believe before the backend has given one.
 *
 * The board has no battery-backed clock, and certificate dates are checked.
 * What the device knows after power-up is a floor: a time that has certainly
 * passed (the day of the build, or the latest time the backend gave).
 *
 *   NTP      Anyone on the way can fake it. An answer below the floor is wrong
 *            and is not believed.
 *   A certificate that is not valid yet. If NTP is blocked, the floor can lie
 *            before the day on which the backend's certificate was renewed, and
 *            the device could never connect again. But that certificate is
 *            itself a clock: a trusted authority signs it, for this host, and
 *            never before its first day. So if that date is the ONLY thing
 *            wrong with the chain, the first day has passed, and the clock may
 *            be moved up to it. The refused connection stays refused; the next
 *            one is checked in full again. Someone who replays the certificate
 *            can only tell the device a time that is true.
 *
 * No hardware calls.
 */
#ifndef SB_CLOCK_H
#define SB_CLOCK_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The same value as MBEDTLS_X509_BADCERT_FUTURE (sb_trust.c compares them). */
#define SB_CLOCK_CERT_FUTURE 0x0200u

/* What was found while one chain of certificates was checked. */
typedef struct {
    uint32_t flags;      /* of all certificates together */
    uint64_t not_before; /* the latest first day among those that are not valid yet */
} sb_clock_chain_t;

/* One certificate: its flags, and the first moment it is valid. */
void sb_clock_chain_add(sb_clock_chain_t *c, uint32_t flags, uint64_t not_before);

/* The chain is complete. Returns the time that must have been reached, or 0
 * when the chain has any other fault, or none. */
uint64_t sb_clock_chain_time(const sb_clock_chain_t *c);

/* Move the clock up to not_before? Only when nobody has told the time yet, and
 * never back. */
bool sb_clock_may_raise(uint64_t now, bool is_set, uint64_t not_before);

/* Is this answer from NTP possible at all? */
bool sb_clock_believes_ntp(uint64_t answer, uint64_t floor);

/* Unix time of a date in UTC. year 1970 to 9999, month 1 to 12. */
uint64_t sb_clock_unix(int year, int month, int day, int hour, int minute, int second);

#ifdef __cplusplus
}
#endif

#endif /* SB_CLOCK_H */
