/*
 * tool_qr_dump.c - helper program for py/test_qr_decode.py. Not a test itself.
 *
 * It draws the QR screen exactly as the display driver will: through
 * sb_qr_render_strip(), strip by strip, in RGB565. So what the Python test
 * decodes is the picture the device would show, pixel for pixel.
 *
 * Usage:
 *   tool_qr_dump render <payload file> <out.pgm> [strip rows] [matrix file]
 *       Reads the payload (any bytes) from the file, encodes it, renders the
 *       whole 240 x 320 screen in strips of `strip rows` rows (default 32)
 *       and writes it as a binary PGM (P5, 8-bit grey): 0 for the foreground
 *       colour, 255 for the background colour. If a matrix file is named, the
 *       modules are also written there as text, one row per line, '1' = dark,
 *       read through sb_qr_module().
 *   tool_qr_dump plan <length>
 *       Only works out the layout for a payload of that many bytes.
 *
 * Both print one line of key=value pairs on stdout:
 *   len=192 version=8 ecc=L modules=49 module_px=4 square_px=228 x0=6 y0=0
 *   qr_x=22 qr_y=16 text_y=228 text_rows=92
 * On a refusal they print "error=<NAME>" and exit with status 3.
 * Exit status 2 means a usage or file error.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sb_qr.h"

/* Real RGB565 black on white, as the device will draw it. */
#define FG ((uint16_t)0x0000)
#define BG ((uint16_t)0xFFFF)

#define MAX_STRIP_ROWS 320u

/* Room for one byte more than protocol.md allows (512), so that an over-long
 * payload reaches sb_qr_encode and is refused there, not here. */
static uint8_t g_payload[2048];
static sb_qr_t g_qr;
static uint16_t g_strip[SB_QR_SCREEN_W * MAX_STRIP_ROWS];
static uint8_t g_grey[SB_QR_SCREEN_W * SB_QR_SCREEN_H];

static const char *err_name(sb_qr_err_t e)
{
    switch (e) {
    case SB_QR_OK: return "OK";
    case SB_QR_ERR_ARG: return "ARG";
    case SB_QR_ERR_EMPTY: return "EMPTY";
    case SB_QR_ERR_TOO_LONG: return "TOO_LONG";
    case SB_QR_ERR_ENCODE: return "ENCODE";
    case SB_QR_ERR_NOT_ENCODED: return "NOT_ENCODED";
    case SB_QR_ERR_RANGE: return "RANGE";
    case SB_QR_ERR_BUFFER: return "BUFFER";
    default: return "UNKNOWN";
    }
}

static void print_layout(size_t len, const sb_qr_layout_t *lay)
{
    printf("len=%zu version=%u ecc=%c modules=%u module_px=%u square_px=%u x0=%u y0=%u "
           "qr_x=%u qr_y=%u text_y=%u text_rows=%u\n",
           len, (unsigned)lay->version, lay->ecc == SB_QR_ECC_M ? 'M' : 'L',
           (unsigned)lay->modules, (unsigned)lay->module_px, (unsigned)lay->square_px,
           (unsigned)lay->x0, (unsigned)lay->y0, (unsigned)lay->qr_x, (unsigned)lay->qr_y,
           (unsigned)lay->text_y, (unsigned)lay->text_rows);
}

static int usage(void)
{
    fprintf(stderr, "usage: tool_qr_dump render <payload file> <out.pgm> [strip rows] "
                    "[matrix file]\n       tool_qr_dump plan <length>\n");
    return 2;
}

/* A decimal number from 0 to max. Returns false for anything else. */
static bool parse_number(const char *s, unsigned long max, unsigned long *out)
{
    char *end = NULL;
    unsigned long v;

    if (s[0] < '0' || s[0] > '9') {
        return false;
    }
    errno = 0;
    v = strtoul(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v > max) {
        return false;
    }
    *out = v;
    return true;
}

static int cmd_plan(const char *arg)
{
    unsigned long len;
    sb_qr_layout_t lay;
    sb_qr_err_t err;

    if (!parse_number(arg, 1000000ul, &len)) {
        return usage();
    }
    err = sb_qr_plan((size_t)len, &lay);
    if (err != SB_QR_OK) {
        printf("error=%s\n", err_name(err));
        return 3;
    }
    print_layout((size_t)len, &lay);
    return 0;
}

static int cmd_render(const char *in_path, const char *out_path, const char *rows_arg,
                      const char *matrix_path)
{
    unsigned long strip_rows = 32;
    const sb_qr_layout_t *lay;
    sb_qr_err_t err;
    size_t len;
    size_t i;
    unsigned y;
    FILE *f;

    if (rows_arg != NULL &&
        (!parse_number(rows_arg, MAX_STRIP_ROWS, &strip_rows) || strip_rows == 0)) {
        return usage();
    }

    f = fopen(in_path, "rb");
    if (f == NULL) {
        fprintf(stderr, "tool_qr_dump: cannot read %s\n", in_path);
        return 2;
    }
    len = fread(g_payload, 1, sizeof g_payload, f);
    if (ferror(f) != 0 || (len == sizeof g_payload && fgetc(f) != EOF)) {
        fclose(f);
        fprintf(stderr, "tool_qr_dump: %s is unreadable or over %zu bytes\n", in_path,
                sizeof g_payload);
        return 2;
    }
    fclose(f);

    sb_qr_init(&g_qr);
    err = sb_qr_encode(&g_qr, g_payload, len);
    if (err != SB_QR_OK) {
        printf("error=%s\n", err_name(err));
        return 3;
    }
    lay = sb_qr_layout(&g_qr);
    if (lay == NULL) {
        printf("error=NOT_ENCODED\n");
        return 3;
    }

    /* The whole screen, strip by strip, the way the display driver does it. */
    for (y = 0; y < SB_QR_SCREEN_H; y += (unsigned)strip_rows) {
        unsigned rows = SB_QR_SCREEN_H - y < strip_rows ? SB_QR_SCREEN_H - y : (unsigned)strip_rows;
        size_t n = (size_t)rows * SB_QR_SCREEN_W;

        err = sb_qr_render_strip(&g_qr, (uint16_t)y, (uint16_t)rows, FG, BG, g_strip, n);
        if (err != SB_QR_OK) {
            printf("error=%s\n", err_name(err));
            return 3;
        }
        for (i = 0; i < n; i++) {
            uint16_t c = g_strip[i];
            /* 128 would mean the renderer wrote a colour it was not given. */
            g_grey[(size_t)y * SB_QR_SCREEN_W + i] = (uint8_t)(c == FG ? 0 : c == BG ? 255 : 128);
        }
    }

    f = fopen(out_path, "wb");
    if (f == NULL) {
        fprintf(stderr, "tool_qr_dump: cannot write %s\n", out_path);
        return 2;
    }
    fprintf(f, "P5\n%u %u\n255\n", SB_QR_SCREEN_W, SB_QR_SCREEN_H);
    if (fwrite(g_grey, 1, sizeof g_grey, f) != sizeof g_grey || fclose(f) != 0) {
        fprintf(stderr, "tool_qr_dump: write to %s failed\n", out_path);
        return 2;
    }

    if (matrix_path != NULL) {
        int mx, my;

        f = fopen(matrix_path, "w");
        if (f == NULL) {
            fprintf(stderr, "tool_qr_dump: cannot write %s\n", matrix_path);
            return 2;
        }
        for (my = 0; my < (int)lay->modules; my++) {
            for (mx = 0; mx < (int)lay->modules; mx++) {
                fputc(sb_qr_module(&g_qr, mx, my) ? '1' : '0', f);
            }
            fputc('\n', f);
        }
        if (fclose(f) != 0) {
            fprintf(stderr, "tool_qr_dump: write to %s failed\n", matrix_path);
            return 2;
        }
    }

    print_layout(len, lay);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "plan") == 0) {
        return cmd_plan(argv[2]);
    }
    if (argc >= 4 && argc <= 6 && strcmp(argv[1], "render") == 0) {
        return cmd_render(argv[2], argv[3], argc >= 5 ? argv[4] : NULL,
                          argc >= 6 ? argv[5] : NULL);
    }
    return usage();
}
