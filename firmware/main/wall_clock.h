/*
 * wall_clock.h - the time of day, needed to check certificate dates.
 *
 * The board has no battery-backed clock. After power-up the time is, in this
 * order: the latest time the backend ever gave (kept in NVS), or the day this
 * firmware was built, whichever is later; then network time (NTP, which
 * anyone on the way could fake); then the time in the backend's "ready"
 * message, which is authenticated and is believed from then on.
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
/* The time from the backend. */
void wall_clock_from_backend(uint64_t unix_time);
/* Unix time, or 0 while wall_clock_is_set() is false. */
uint64_t wall_clock_now(void);

#endif /* WALL_CLOCK_H */
