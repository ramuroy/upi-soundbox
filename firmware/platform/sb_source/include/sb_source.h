/*
 * sb_source.h - the power task (decision UP-008): reads the CC pins every
 * 5 ms and applies the limits itself, without a detour through another task,
 * because USB Type-C gives 60 ms in all to draw less after a change.
 *
 * It starts limited. "careful" lowers the limits further: after a restart
 * caused by low voltage, and while announce says that a sound was cut off.
 */
#ifndef SB_SOURCE_H
#define SB_SOURCE_H

#include "sb_power.h"

/* Runs in the power task when the class changes. warning: the text to show,
 * or NULL. Return false when it could not be passed on: it is told again. */
typedef bool (*sb_source_fn)(sb_power_class_t cls, const char *warning);

bool sb_source_init(bool careful, sb_source_fn on_change);

/* Any task. The power task applies it within 5 ms. */
void sb_source_careful(bool careful);

#endif /* SB_SOURCE_H */
