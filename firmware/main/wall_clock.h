/*
 * wall_clock.h - the time of day, needed to check certificate dates.
 *
 * The board has no battery-backed clock. After power-up the time is, in this
 * order: the latest time the backend ever gave (kept in NVS), or the day this
 * firmware was built, whichever is later; then network time (NTP, which
 * anyone on the way could fake, but not to a time before that one); then the
 * time in the backend's "ready" message, which is authenticated and is
 * believed from then on. When NTP does not answer, the backend's certificate
 * can move the clock up (sb_clock.h says why that is safe).
 */
#ifndef WALL_CLOCK_H
#define WALL_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* Set the clock to the latest time known for certain. */
void wall_clock_init(void);
/* The network is up: ask NTP. */
void wall_clock_ask_network(void);
/* NTP or the backend has answered since power-up. */
bool wall_clock_is_set(void);
/* The backend's certificate was refused only because its first day has not
 * come yet by this clock (0: that was not so). */
void wall_clock_from_certificate(uint64_t first_day);
/* The time from the backend. */
void wall_clock_from_backend(uint64_t unix_time);
/* Unix time, or 0 while wall_clock_is_set() is false. */
uint64_t wall_clock_now(void);

#endif /* WALL_CLOCK_H */
