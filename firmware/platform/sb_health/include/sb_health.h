/*
 * sb_health.h - the watchdogs and the reason for the last start.
 *
 * Decision UP-009: the chip's own watchdogs are the hardware watchdogs of
 * this product, and the firmware never disables them. There are three:
 *   interrupt watchdog (300 ms) and task watchdog (8 s): ESP-IDF runs them.
 *       Every task of this project that must not hang registers with
 *       sb_health_watch() and calls sb_health_alive() in its loop.
 *   RTC watchdog (15 s): started by the bootloader. ESP-IDF would switch it
 *       off before app_main(); sdkconfig.defaults prevents that, and the
 *       application task feeds it. It resets the chip even when interrupts
 *       and both CPUs are stuck.
 * There is no function here to stop or lengthen any of them.
 */
#ifndef SB_HEALTH_H
#define SB_HEALTH_H

#include "sb_link.h"

/* Put the calling task under the task watchdog. */
void sb_health_watch(void);
/* The calling task is alive. At least every 2 s. */
void sb_health_alive(void);
/* The application task only: feed the RTC watchdog as well. Also called
 * between the slow steps of the start-up. */
void sb_health_feed(void);

sb_link_reset_t sb_health_reset_reason(void);
/* The supply failed during a sound (sb_announce.h). The chip itself cannot tell
 * that from switching on: the supervisor resets it first. From here on the
 * reason is "low voltage". */
void sb_health_low_voltage(void);
const char *sb_health_reset_text(void);

/* Development builds: log the free heap and the least stack that each task has
 * ever had left. Release builds: nothing. */
void sb_health_log(void);

/* Restart on purpose. */
void sb_health_restart(const char *why) __attribute__((noreturn));

#endif /* SB_HEALTH_H */
