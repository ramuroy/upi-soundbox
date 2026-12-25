/*
 * sb_qr.c - see sb_qr.h.
 */
#include "sb_qr.h"

#include <string.h>

#include "qrcodegen.h"

#define SB_QR_MAGIC UINT32_C(0x53425152) /* "SBQR" */

/* ---- Compile-time proof that the sizes fit ------------------------------ */

/* Our buffer length is the one the vendored encoder asks for. */
_Static_assert(SB_QR_BUF_LEN == qrcodegen_BUFFER_LEN_FOR_VERSION(SB_QR_MAX_VERSION),
               "SB_QR_BUF_LEN does not match the encoder");
_Static_assert(SB_QR_BUF_LEN == 597u, "version 13 needs 597 bytes");
/* The payload is copied into the work buffer before encoding. */
_Static_assert(SB_QR_MAX_PAYLOAD <= SB_QR_BUF_LEN, "payload must fit the work buffer");
/* Version 13 at 3 px and version 8 at 4 px fit the panel width and height. */
_Static_assert((SB_QR_MAX_MODULES + 2u * SB_QR_QUIET_MODULES) * SB_QR_PX_SMALL <= SB_QR_SCREEN_W,
               "version 13 at 3 px must fit 240 pixels");
_Static_assert((17u + 4u * SB_QR_LARGE_MAX_VERSION + 2u * SB_QR_QUIET_MODULES) * SB_QR_PX_LARGE <=
                   SB_QR_SCREEN_W,
               "version 8 at 4 px must fit 240 pixels");
_Static_assert(SB_QR_SCREEN_W <= SB_QR_SCREEN_H, "the square must also fit the height");
/* ... and version 14 would not, which is why 13 is the limit. */
_Static_assert((17u + 4u * (SB_QR_MAX_VERSION + 1u) + 2u * SB_QR_QUIET_MODULES) * SB_QR_PX_SMALL >
                   SB_QR_SCREEN_W,
               "SB_QR_MAX_VERSION is not the largest version that fits");
_Static_assert(SB_QR_MAX_VERSION <= (unsigned)qrcodegen_VERSION_MAX, "version out of range");
_Static_assert(SB_QR_MAX_MODULES <= 255u, "modules must fit uint8_t");

/*
 * Bytes that fit in byte mode, by version, from ISO/IEC 18004 table 7
 * (data codewords minus the 4-bit mode and the 8- or 16-bit length field).
 * Index 0 is unused. test_qr.c checks every entry against the encoder: the
 * stated length encodes at that version and one byte more does not.
 */
static const uint16_t cap_m[SB_QR_LARGE_MAX_VERSION + 1u] = {
    0, 14, 26, 42, 62, 84, 106, 122, 152
};
static const uint16_t cap_l[SB_QR_MAX_VERSION + 1u] = {
    0, 17, 32, 53, 78, 106, 134, 154, 192, 230, 271, 321, 367, 425
};

_Static_assert(sizeof cap_m / sizeof cap_m[0] == SB_QR_LARGE_MAX_VERSION + 1u, "cap_m size");
_Static_assert(sizeof cap_l / sizeof cap_l[0] == SB_QR_MAX_VERSION + 1u, "cap_l size");

/* Fills *out for a version (1..13) and level. Pure arithmetic. */
static void layout_for(unsigned version, sb_qr_ecc_t ecc, sb_qr_layout_t *out)
{
    unsigned modules = 17u + 4u * version;
    unsigned px = version <= SB_QR_LARGE_MAX_VERSION ? SB_QR_PX_LARGE : SB_QR_PX_SMALL;
    unsigned square = (modules + 2u * SB_QR_QUIET_MODULES) * px; /* at most 231 */
    unsigned x0 = (SB_QR_SCREEN_W - square) / 2u;

    out->version = (uint8_t)version;
    out->ecc = ecc;
    out->modules = (uint8_t)modules;
    out->module_px = (uint8_t)px;
    out->square_px = (uint16_t)square;
    out->x0 = (uint16_t)x0;
    out->y0 = 0;
    out->qr_x = (uint16_t)(x0 + SB_QR_QUIET_MODULES * px);
    out->qr_y = (uint16_t)(SB_QR_QUIET_MODULES * px);
    out->text_y = (uint16_t)square;
    out->text_rows = (uint16_t)(SB_QR_SCREEN_H - square);
}

/*
 * True when *qr holds a code whose stored numbers agree with each other.
 * Everything the reader functions index with is checked here, so a struct
 * that was never encoded, or was overwritten, is refused instead of read
 * out of bounds (and the encoder's own assertions cannot fire).
 */
static bool is_sound(const sb_qr_t *qr)
{
    unsigned v;

    if (qr == NULL || qr->magic != SB_QR_MAGIC) {
        return false;
    }
    v = qr->layout.version;
    if (v < 1u || v > SB_QR_MAX_VERSION) {
        return false;
    }
    if (qr->layout.modules != 17u + 4u * v || qr->code[0] != qr->layout.modules) {
        return false;
    }
    return qr->layout.ecc == SB_QR_ECC_L || qr->layout.ecc == SB_QR_ECC_M;
}

void sb_qr_init(sb_qr_t *qr)
{
    if (qr != NULL) {
        memset(qr, 0, sizeof *qr);
    }
}

sb_qr_err_t sb_qr_plan(size_t len, sb_qr_layout_t *out)
{
    unsigned v;

    if (out == NULL) {
        return SB_QR_ERR_ARG;
    }
    if (len == 0) {
        return SB_QR_ERR_EMPTY;
    }
    if (len > SB_QR_MAX_PAYLOAD) {
        return SB_QR_ERR_TOO_LONG;
    }
    /* Level M, if that keeps the large modules. */
    for (v = 1; v <= SB_QR_LARGE_MAX_VERSION; v++) {
        if (len <= cap_m[v]) {
            layout_for(v, SB_QR_ECC_M, out);
            return SB_QR_OK;
        }
    }
    /* Otherwise level L at the smallest version. */
    for (v = 1; v <= SB_QR_MAX_VERSION; v++) {
        if (len <= cap_l[v]) {
            layout_for(v, SB_QR_ECC_L, out);
            return SB_QR_OK;
        }
    }
    return SB_QR_ERR_TOO_LONG; /* not reached: len <= cap_l[13] */
}

sb_qr_err_t sb_qr_encode(sb_qr_t *qr, const uint8_t *data, size_t len)
{
    sb_qr_layout_t lay;
    sb_qr_err_t err;
    bool ok;

    if (qr == NULL) {
        return SB_QR_ERR_ARG;
    }
    qr->magic = 0; /* holds no code until the end */
    qr->code[0] = 0;
    if (data == NULL) {
        return SB_QR_ERR_ARG;
    }
    err = sb_qr_plan(len, &lay);
    if (err != SB_QR_OK) {
        return err;
    }

    /*
     * The encoder reads the data from, and scribbles over, its work buffer.
     * len <= SB_QR_MAX_PAYLOAD <= SB_QR_BUF_LEN (asserted above).
     * Version and level are fixed by the plan: min = max = lay.version and
     * no level boost, so the encoder has no choice left to make. Both
     * buffers are SB_QR_BUF_LEN long, which covers every version <= 13.
     */
    memcpy(qr->work, data, len);
    ok = qrcodegen_encodeBinary(qr->work, len, qr->code,
                                lay.ecc == SB_QR_ECC_M ? qrcodegen_Ecc_MEDIUM : qrcodegen_Ecc_LOW,
                                (int)lay.version, (int)lay.version, qrcodegen_Mask_AUTO, false);
    /* The work buffer held a copy of the payload: do not leave it around. */
    memset(qr->work, 0, sizeof qr->work);
    if (!ok || qr->code[0] != lay.modules) {
        qr->code[0] = 0;
        return SB_QR_ERR_ENCODE;
    }
    qr->layout = lay;
    qr->magic = SB_QR_MAGIC;
    return SB_QR_OK;
}

bool sb_qr_is_encoded(const sb_qr_t *qr)
{
    return is_sound(qr);
}

const sb_qr_layout_t *sb_qr_layout(const sb_qr_t *qr)
{
    return is_sound(qr) ? &qr->layout : NULL;
}

bool sb_qr_module(const sb_qr_t *qr, int x, int y)
{
    int n;

    if (!is_sound(qr)) {
        return false;
    }
    n = (int)qr->layout.modules;
    if (x < 0 || y < 0 || x >= n || y >= n) {
        return false;
    }
    return qrcodegen_getModule(qr->code, x, y);
}

sb_qr_err_t sb_qr_render_strip(const sb_qr_t *qr, uint16_t y, uint16_t rows, uint16_t fg,
                               uint16_t bg, uint16_t *buf, size_t cap_pixels)
{
    sb_qr_layout_t lay;
    unsigned modules;
    unsigned px;
    unsigned qr_y_end;
    unsigned r;
    unsigned prev_module_row = 0;
    uint16_t *prev_row = NULL;

    if (qr == NULL || buf == NULL) {
        return SB_QR_ERR_ARG;
    }
    if (!is_sound(qr)) {
        return SB_QR_ERR_NOT_ENCODED;
    }
    /* y <= 65535 and rows <= 65535, so the sum cannot overflow unsigned. */
    if (rows == 0 || (unsigned)y + (unsigned)rows > SB_QR_SCREEN_H) {
        return SB_QR_ERR_RANGE;
    }
    /* rows <= 320 here, so 240 * rows <= 76800: no overflow. */
    if (cap_pixels < (size_t)SB_QR_SCREEN_W * (size_t)rows) {
        return SB_QR_ERR_BUFFER;
    }

    /*
     * Positions come from the version alone, not from the stored layout
     * fields, so nothing but a checked version decides where pixels go.
     */
    layout_for(qr->layout.version, qr->layout.ecc, &lay);
    modules = lay.modules;
    px = lay.module_px;
    qr_y_end = (unsigned)lay.qr_y + modules * px; /* first row below the modules */

    for (r = 0; r < rows; r++) {
        unsigned sy = (unsigned)y + r;              /* screen row, 0..319 */
        uint16_t *row = buf + (size_t)r * SB_QR_SCREEN_W;
        unsigned x;

        if (sy < lay.qr_y || sy >= qr_y_end) {
            /* Quiet zone above or below the modules, or the text area. */
            for (x = 0; x < SB_QR_SCREEN_W; x++) {
                row[x] = bg;
            }
            continue;
        }

        {
            unsigned my = (sy - lay.qr_y) / px; /* module row, 0..modules-1 */
            unsigned mx;

            if (prev_row != NULL && my == prev_module_row) {
                /* Same module row as the screen row just drawn. */
                memcpy(row, prev_row, SB_QR_SCREEN_W * sizeof row[0]);
                continue;
            }
            for (x = 0; x < SB_QR_SCREEN_W; x++) {
                row[x] = bg;
            }
            for (mx = 0; mx < modules; mx++) {
                if (qrcodegen_getModule(qr->code, (int)mx, (int)my)) {
                    /*
                     * Last pixel written: qr_x + modules * px - 1
                     *   = x0 + (modules + 4) * px - 1 < x0 + square_px <= 240.
                     */
                    unsigned left = (unsigned)lay.qr_x + mx * px;
                    unsigned i;
                    for (i = 0; i < px; i++) {
                        row[left + i] = fg;
                    }
                }
            }
            prev_row = row;
            prev_module_row = my;
        }
    }
    return SB_QR_OK;
}
