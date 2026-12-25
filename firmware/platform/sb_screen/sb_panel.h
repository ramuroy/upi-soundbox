/* sb_panel.h - the ST7789VI panel on SPI (private to sb_screen). */
#ifndef SB_PANEL_H
#define SB_PANEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* max_bytes: longest single write of pixels. *answers: the panel gave an ID.
 * Without one it is started all the same: a broken read line alone must not
 * cost the picture. */
bool sb_panel_init(size_t max_bytes, bool *answers);
/* Rows y .. y + rows - 1, full width. Waits until the data is sent. */
bool sb_panel_write(uint16_t y, uint16_t rows, const uint16_t *pixels);
void sb_panel_backlight(uint8_t pct);

#endif /* SB_PANEL_H */
