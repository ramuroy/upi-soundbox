/*
 * sb_screen.h - the display task: takes the newest screen and draws it.
 */
#ifndef SB_SCREEN_H
#define SB_SCREEN_H

#include "sb_ui.h"

/* Reset the panel, start the task. The backlight stays off until the first
 * screen is drawn. */
bool sb_screen_init(void);

/* False: the panel did not answer when asked for its ID (board rule F9).
 * It is drawn on all the same. */
bool sb_screen_panel_found(void);

/* Draw this. The screen is copied; if one is still waiting it is replaced:
 * only the newest matters. Never waits. One task only. */
void sb_screen_show(const sb_ui_screen_t *s);

/* Brightness wanted (0 to 100) and the most the USB source allows. The lower
 * one counts, at once. Any task. */
void sb_screen_brightness(uint8_t pct);
void sb_screen_cap(uint8_t pct);
/* The backlight goes off and stays off until the next restart, whatever the
 * other two are told. For eFuse writes (board rule F4). */
void sb_screen_dark(void);

#endif /* SB_SCREEN_H */
