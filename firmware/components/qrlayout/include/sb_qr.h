/*
 * sb_qr.h - the sale QR code: encoding, where it sits on the screen, and
 * drawing it one strip at a time.
 *
 * Portable C11. No ESP-IDF, FreeRTOS or hardware headers, no allocation,
 * no recursion, no floating point. The QR encoder itself is Project Nayuki's
 * library, vendored unmodified in components/qrcodegen.
 *
 * What this component decides (docs/architecture.md 6.4, hardware report
 * 2.1 to 2.3, decision UP-014):
 *
 *   - The payload (the gateway's "upi://..." string) is encoded byte for
 *     byte in QR byte mode. Nothing is trimmed, re-cased or re-encoded.
 *   - Error-correction level: M when the payload fits version 8 or lower at
 *     level M (up to 152 bytes); otherwise L at the smallest version that
 *     holds it (up to version 13, 425 bytes). The level is never raised
 *     behind our back.
 *   - Module size on the 240 x 320 panel: 4 pixels up to version 8,
 *     3 pixels for versions 9 to 13. Version 14 would need 81 modules with
 *     the quiet zone, which is 243 pixels at 3 px: it does not fit, so a
 *     payload over 425 bytes is refused with SB_QR_ERR_TOO_LONG.
 *   - Quiet zone: 4 modules on every side (ISO/IEC 18004), drawn in the
 *     background colour as part of the "square".
 *   - Position: the square is centred left to right and starts at screen
 *     row 0. Every row below the square is the text area.
 *
 * Use:
 *     static sb_qr_t qr;                      (about 1.2 KB, not on a stack)
 *     static uint16_t strip[240 * 32];        (15 KB, one strip of 32 rows)
 *     if (sb_qr_encode(&qr, upi, upi_len) == SB_QR_OK) {
 *         const sb_qr_layout_t *lay = sb_qr_layout(&qr);
 *         for (y = 0; y < lay->text_y; y += 32) {
 *             rows = lay->text_y - y < 32 ? lay->text_y - y : 32;
 *             sb_qr_render_strip(&qr, y, rows, BLACK, WHITE, strip, 240 * 32);
 *             ... send 240 x rows pixels to the display at row y ...
 *         }
 *         ... draw the text in rows lay->text_y .. 319 ...
 *     }
 */
#ifndef SB_QR_H
#define SB_QR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The panel, portrait: 240 pixels wide, 320 rows. */
#define SB_QR_SCREEN_W 240u
#define SB_QR_SCREEN_H 320u

/* Quiet zone on each side, in modules. */
#define SB_QR_QUIET_MODULES 4u

/* Largest version that is ever drawn, and what follows from it. */
#define SB_QR_MAX_VERSION 13u
#define SB_QR_MAX_MODULES (17u + 4u * SB_QR_MAX_VERSION) /* 69 */

/* Versions up to this one get the large module. */
#define SB_QR_LARGE_MAX_VERSION 8u
#define SB_QR_PX_LARGE 4u /* versions 1 to 8 */
#define SB_QR_PX_SMALL 3u /* versions 9 to 13 */

/* Longest payload that can be shown: version 13, level L, byte mode. */
#define SB_QR_MAX_PAYLOAD 425u
/* Longest payload that still gets level M and 4 px modules (version 8-M). */
#define SB_QR_MAX_PAYLOAD_M 152u
/* Longest payload that still gets 4 px modules (version 8-L). */
#define SB_QR_MAX_PAYLOAD_LARGE 192u

/*
 * Bytes the encoder needs for one version-13 symbol:
 * (69 * 69 + 7) / 8 + 1 = 597. sb_qr.c checks at compile time that this is
 * what the vendored library asks for.
 */
#define SB_QR_BUF_LEN ((SB_QR_MAX_MODULES * SB_QR_MAX_MODULES + 7u) / 8u + 1u)

typedef enum {
    SB_QR_OK = 0,
    SB_QR_ERR_ARG,         /* a NULL pointer */
    SB_QR_ERR_EMPTY,       /* payload length 0 */
    SB_QR_ERR_TOO_LONG,    /* over SB_QR_MAX_PAYLOAD: too long for this screen */
    SB_QR_ERR_ENCODE,      /* the encoder refused; cannot happen within the limits */
    SB_QR_ERR_NOT_ENCODED, /* the sb_qr_t holds no code */
    SB_QR_ERR_RANGE,       /* rows outside the screen, or zero rows */
    SB_QR_ERR_BUFFER       /* the pixel buffer is too small */
} sb_qr_err_t;

typedef enum {
    SB_QR_ECC_L = 0, /* about 7 % of codewords recoverable */
    SB_QR_ECC_M = 1  /* about 15 % */
} sb_qr_ecc_t;

/* Where the code sits on the screen. All values are pixels or counts. */
typedef struct {
    uint8_t version;    /* 1..13 */
    sb_qr_ecc_t ecc;
    uint8_t modules;    /* per side, without the quiet zone: 17 + 4 * version */
    uint8_t module_px;  /* 4 or 3 */
    uint16_t square_px; /* (modules + 8) * module_px: the code with its quiet zone */
    uint16_t x0;        /* left edge of the square: (240 - square_px) / 2 */
    uint16_t y0;        /* top edge of the square: always 0 */
    uint16_t qr_x;      /* left edge of module column 0: x0 + 4 * module_px */
    uint16_t qr_y;      /* top edge of module row 0: y0 + 4 * module_px */
    uint16_t text_y;    /* first row below the square */
    uint16_t text_rows; /* 320 - text_y: rows left for text */
} sb_qr_layout_t;

/*
 * One encoded code. The caller owns it; keep it in static storage, not on a
 * small task stack (2 * 597 bytes plus the layout). Treat the members as
 * private: read them through the functions below.
 */
typedef struct {
    uint32_t magic;               /* set only by a successful sb_qr_encode */
    sb_qr_layout_t layout;
    uint8_t code[SB_QR_BUF_LEN];  /* the modules, in the encoder's own format */
    uint8_t work[SB_QR_BUF_LEN];  /* scratch for the encoder */
} sb_qr_t;

/* Empties *qr so that it holds no code. NULL is ignored. */
void sb_qr_init(sb_qr_t *qr);

/*
 * Works out version, level and screen layout for a payload of `len` bytes
 * without encoding anything. The answer depends only on the length, because
 * byte mode is always used.
 * Returns SB_QR_OK, SB_QR_ERR_EMPTY, SB_QR_ERR_TOO_LONG or SB_QR_ERR_ARG.
 * On an error *out is not written.
 */
sb_qr_err_t sb_qr_plan(size_t len, sb_qr_layout_t *out);

/*
 * Encodes data[0..len) byte for byte. Any byte value is allowed; the data
 * need not be text and is not copied anywhere but into the code.
 * On success *qr holds the code and its layout. On any error *qr holds no
 * code (an earlier code in it is gone).
 * `data` must not point into *qr.
 */
sb_qr_err_t sb_qr_encode(sb_qr_t *qr, const uint8_t *data, size_t len);

/* True when *qr holds a code. */
bool sb_qr_is_encoded(const sb_qr_t *qr);

/* The layout of the code in *qr, or NULL when it holds none. */
const sb_qr_layout_t *sb_qr_layout(const sb_qr_t *qr);

/*
 * True when the module in column x, row y is dark. x and y count from the
 * top left module, without the quiet zone. False for any position outside
 * the code and when *qr holds no code.
 */
bool sb_qr_module(const sb_qr_t *qr, int x, int y);

/*
 * Draws screen rows y .. y + rows - 1, all 240 pixels of each, into buf:
 * buf[r * 240 + x] is the pixel in screen row y + r, column x.
 *
 *   fg   value written for a dark module
 *   bg   value written everywhere else: light modules, the quiet zone, the
 *        margins beside the square and any row below the square
 *
 * fg and bg are written exactly as given. The function does not know or
 * care about byte order: for an ST7789 over SPI (big-endian on the wire)
 * pass constants that are already byte-swapped.
 *
 * cap_pixels is the size of buf in pixels (uint16_t elements); it must be
 * at least 240 * rows.
 *
 * Errors: SB_QR_ERR_ARG (NULL), SB_QR_ERR_NOT_ENCODED, SB_QR_ERR_RANGE
 * (rows == 0, or y + rows > 320), SB_QR_ERR_BUFFER (cap_pixels too small).
 * On an error buf is not written.
 */
sb_qr_err_t sb_qr_render_strip(const sb_qr_t *qr, uint16_t y, uint16_t rows, uint16_t fg,
                               uint16_t bg, uint16_t *buf, size_t cap_pixels);

#ifdef __cplusplus
}
#endif

#endif /* SB_QR_H */
