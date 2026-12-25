/*
 * sb_ui.h - the screens, as data, and how to draw them in strips.
 *
 * One task composes a screen (sb_ui_sale, sb_ui_menu, ...): a list of
 * coloured bands and text lines, and at most one QR code. It is a plain
 * value with no pointers in it, so it can be copied to the task that owns
 * the panel. That task draws it with sb_ui_strip, a few rows at a time, so
 * no frame buffer of 150 KB is needed.
 *
 * Colours are RGB565 with the bytes already swapped for the ST7789 on SPI
 * (sent high byte first, read from memory by DMA): use SB_UI_RGB.
 */
#ifndef SB_UI_H
#define SB_UI_H

#include "sb_font.h"
#include "sb_menu.h"
#include "sb_qr.h"
#include "sb_sale.h"
#include "sb_setup.h"
#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_UI_COLS SB_QR_SCREEN_W
#define SB_UI_ROWS SB_QR_SCREEN_H

#define SB_UI_RGB565(r, g, b) \
    ((uint16_t)((((uint32_t)(r) & 0xF8u) << 8) | (((uint32_t)(g) & 0xFCu) << 3) | ((uint32_t)(b) >> 3)))
#define SB_UI_SWAP(v) ((uint16_t)((((v) & 0xFFu) << 8) | (((v) >> 8) & 0xFFu)))
#define SB_UI_RGB(r, g, b) SB_UI_SWAP(SB_UI_RGB565(r, g, b))

#define SB_UI_BLACK SB_UI_RGB(0, 0, 0)
#define SB_UI_WHITE SB_UI_RGB(255, 255, 255)
#define SB_UI_GREY SB_UI_RGB(90, 90, 90)
#define SB_UI_GREEN SB_UI_RGB(0, 110, 50)
#define SB_UI_RED SB_UI_RGB(170, 0, 0)
#define SB_UI_AMBER SB_UI_RGB(255, 190, 0)
#define SB_UI_BLUE SB_UI_RGB(0, 60, 140)

#define SB_UI_TEXT_CHARS 40u /* one line: 240 / 6 */
#define SB_UI_TEXT_SIZE (SB_UI_TEXT_CHARS * 3u + 1u)
#define SB_UI_MAX_LINES 14u
#define SB_UI_MAX_BANDS 4u

typedef enum { SB_UI_LEFT = 0, SB_UI_CENTRE, SB_UI_RIGHT } sb_ui_align_t;

typedef struct {
    uint16_t y;
    uint16_t fg;
    uint8_t font;  /* sb_font_t */
    uint8_t align; /* sb_ui_align_t */
    char text[SB_UI_TEXT_SIZE];
} sb_ui_line_t;

typedef struct {
    uint16_t y;
    uint16_t rows;
    uint16_t colour;
} sb_ui_band_t;

typedef struct {
    uint16_t bg;
    uint8_t line_count;
    uint8_t band_count;
    uint16_t qr_len; /* 0: no QR on this screen */
    char qr[SB_QR_MAX_PAYLOAD + 1u];
    sb_ui_line_t line[SB_UI_MAX_LINES];
    sb_ui_band_t band[SB_UI_MAX_BANDS];
} sb_ui_screen_t;

/* What the amount screen and the menu say besides the sale itself. */
typedef struct {
    const char *trouble;     /* why there is no link, or NULL when there is */
    const char *warning;     /* the weak-USB warning (sb_power), or NULL */
    bool dev_build;          /* the device key is not protected: say so */
    bool update_ready;
} sb_ui_extra_t;

/* The device-information page. NULL strings are left out. */
typedef struct {
    const char *device_id;
    const char *fw;
    const char *voice;
    const char *network;
    const char *power;
    const char *link;
    const char *reset;
} sb_ui_info_t;

/* ---- building blocks ------------------------------------------------ */

void sb_ui_clear(sb_ui_screen_t *s, uint16_t bg);
/* Each returns false when there is no room left. A text too long for its
 * font is drawn in the next smaller one, and cut at 40 characters. Characters
 * without a glyph become "?". */
bool sb_ui_text(sb_ui_screen_t *s, uint16_t y, sb_font_t font, sb_ui_align_t align, uint16_t fg,
                const char *text);
bool sb_ui_band(sb_ui_screen_t *s, uint16_t y, uint16_t rows, uint16_t colour);
/* Text broken at spaces over at most max_lines lines, centred. Returns the
 * row below the last line. */
uint16_t sb_ui_wrapped(sb_ui_screen_t *s, uint16_t y, sb_font_t font, uint16_t fg,
                       const char *text, uint8_t max_lines);

/* ---- the screens ---------------------------------------------------- */

void sb_ui_sale(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *extra);
void sb_ui_menu(sb_ui_screen_t *s, const sb_menu_t *m, const sb_ui_info_t *info,
                const char *update_version);
/* page_url: the address of the set-up page ("http://192.168.4.1/"). */
void sb_ui_setup(sb_ui_screen_t *s, const sb_setup_t *setup, const char *page_url);
/* A plain message: starting, updating, a fault. */
void sb_ui_message(sb_ui_screen_t *s, uint16_t band_colour, const char *title, const char *text);

/* ---- drawing -------------------------------------------------------- */

/* Holds the encoded QR between strips. Keep it in static storage. */
typedef struct {
    sb_qr_t qr;
    bool qr_ok;
} sb_ui_draw_t;

/* Prepare to draw s: encodes its QR if it has one. Returns false if the QR
 * cannot be drawn (it is then left out). */
bool sb_ui_begin(sb_ui_draw_t *d, const sb_ui_screen_t *s);

/* Rows y .. y + rows - 1, 240 pixels each, into buf (cap_pixels of them).
 * False, with buf untouched, when they do not fit or are off the screen. */
bool sb_ui_strip(const sb_ui_draw_t *d, const sb_ui_screen_t *s, uint16_t y, uint16_t rows,
                 uint16_t *buf, size_t cap_pixels);

#ifdef __cplusplus
}
#endif

#endif /* SB_UI_H */
