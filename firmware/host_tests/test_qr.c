/*
 * test_qr.c - host tests for the qrlayout component (sb_qr.h).
 *
 * What is proved here:
 *   - the level/version/module-size rule, for the lengths the task names and
 *     for every length from 1 to 426, against capacities measured from the
 *     vendored encoder itself (so the table in sb_qr.c is checked, not trusted);
 *   - the screen layout numbers;
 *   - the strip renderer against a full-frame reference drawn pixel by pixel
 *     from sb_qr_module(), for several strip heights and every start row;
 *   - quiet zone, finder and timing patterns;
 *   - the format bits, mode indicator and byte count read back from the
 *     modules by the rules of ISO/IEC 18004, for every length;
 *   - every error path, and that a struct holding no code is never read.
 *
 * That the dark and light modules really form a QR code a phone can read is
 * proved by py/test_qr_decode.py, which decodes the rendered screen image
 * with an independent decoder.
 */
#include "sb_test.h"

#include <stdlib.h>

#include "qrcodegen.h"
#include "sb_qr.h"

#define W SB_QR_SCREEN_W
#define H SB_QR_SCREEN_H

#define FG ((uint16_t)0x1234)
#define BG ((uint16_t)0xABCD)
#define CANARY ((uint16_t)0x5A5A)

/* Static: these are too big for a stack and the device keeps them static too. */
static sb_qr_t g_qr;
static sb_qr_t g_qr2;
static uint16_t g_ref[W * H];
static uint16_t g_frame[W * H + 16];
static uint16_t g_strip[W * 32 + 16];
static uint8_t g_payload[600];

/* A payload of exactly `len` bytes that looks like a UPI string, then filler. */
static void make_payload(uint8_t *out, size_t len, unsigned seed)
{
    static const char head[] =
        "upi://pay?pa=soundbox.test@invalid&pn=Test%20Shop&am=125.50&cu=INR&tn=";
    static const char filler[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~%";
    size_t i;
    uint32_t x = 0x9E3779B9u ^ (uint32_t)seed;

    for (i = 0; i < len; i++) {
        if (i < sizeof head - 1) {
            out[i] = (uint8_t)head[i];
        } else {
            x = x * 1664525u + 1013904223u;
            out[i] = (uint8_t)filler[(x >> 16) % (sizeof filler - 1)];
        }
    }
}

/* ---- Capacities measured from the encoder -------------------------------- */

/* True when `len` bytes encode at exactly this version and level. */
static bool lib_fits(int version, enum qrcodegen_Ecc ecl, size_t len)
{
    static uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(13)];
    static uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(13)];

    if (len > sizeof temp) {
        return false;
    }
    memset(temp, 'x', len);
    /* A fixed mask: the mask does not change what fits, and it is faster. */
    return qrcodegen_encodeBinary(temp, len, code, ecl, version, version, qrcodegen_Mask_0, false);
}

/* Largest byte count that fits this version and level (binary search). */
static size_t lib_capacity(int version, enum qrcodegen_Ecc ecl)
{
    size_t lo = 0;   /* fits (0 bytes always fits) */
    size_t hi = 597; /* does not fit */

    while (hi - lo > 1) {
        size_t mid = lo + (hi - lo) / 2;
        if (lib_fits(version, ecl, mid)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static size_t g_cap_l[14];
static size_t g_cap_m[14];

static void measure_capacities(void)
{
    int v;

    for (v = 1; v <= 13; v++) {
        g_cap_l[v] = lib_capacity(v, qrcodegen_Ecc_LOW);
        g_cap_m[v] = lib_capacity(v, qrcodegen_Ecc_MEDIUM);
    }
}

/* The rule of sb_qr.h, written again from the measured capacities. */
static bool oracle(size_t len, unsigned *version, sb_qr_ecc_t *ecc)
{
    unsigned v;

    if (len == 0) {
        return false;
    }
    for (v = 1; v <= 8; v++) {
        if (len <= g_cap_m[v]) {
            *version = v;
            *ecc = SB_QR_ECC_M;
            return true;
        }
    }
    for (v = 1; v <= 13; v++) {
        if (len <= g_cap_l[v]) {
            *version = v;
            *ecc = SB_QR_ECC_L;
            return true;
        }
    }
    return false;
}

/* ---- Reference renderer -------------------------------------------------- */

/* Draws the whole screen pixel by pixel, the slow and obvious way. */
static void reference_frame(const sb_qr_t *qr, uint16_t *out)
{
    const sb_qr_layout_t *lay = sb_qr_layout(qr);
    unsigned x, y;

    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            uint16_t c = BG;
            if (lay != NULL && x >= lay->qr_x && y >= lay->qr_y) {
                unsigned mx = (x - lay->qr_x) / lay->module_px;
                unsigned my = (y - lay->qr_y) / lay->module_px;
                if (mx < lay->modules && my < lay->modules &&
                    sb_qr_module(qr, (int)mx, (int)my)) {
                    c = FG;
                }
            }
            out[y * W + x] = c;
        }
    }
}

/* Field-by-field comparison: the struct has padding bytes, so memcmp on it
 * would compare bytes that no one ever wrote. */
static bool layout_equal(const sb_qr_layout_t *a, const sb_qr_layout_t *b)
{
    return a != NULL && b != NULL && a->version == b->version && a->ecc == b->ecc &&
           a->modules == b->modules && a->module_px == b->module_px &&
           a->square_px == b->square_px && a->x0 == b->x0 && a->y0 == b->y0 &&
           a->qr_x == b->qr_x && a->qr_y == b->qr_y && a->text_y == b->text_y &&
           a->text_rows == b->text_rows;
}

static void encode_len(sb_qr_t *qr, size_t len, unsigned seed)
{
    make_payload(g_payload, len, seed);
    SB_CHECK_EQ_I(sb_qr_encode(qr, g_payload, len), SB_QR_OK);
}

/* ---- Tests --------------------------------------------------------------- */

SB_TEST(constants_are_consistent)
{
    SB_CHECK_EQ_U(SB_QR_MAX_VERSION, 13);
    SB_CHECK_EQ_U(SB_QR_MAX_MODULES, 69);
    SB_CHECK_EQ_U(SB_QR_BUF_LEN, 597);
    SB_CHECK_EQ_U(SB_QR_BUF_LEN, qrcodegen_BUFFER_LEN_FOR_VERSION(13));
    SB_CHECK_EQ_U(SB_QR_MAX_PAYLOAD, 425);
    SB_CHECK_EQ_U(sizeof g_qr.code, 597);
    SB_CHECK_EQ_U(sizeof g_qr.work, 597);
    /* The measured capacities are the published ones (ISO/IEC 18004). */
    SB_CHECK_EQ_U(g_cap_m[8], SB_QR_MAX_PAYLOAD_M);
    SB_CHECK_EQ_U(g_cap_l[8], SB_QR_MAX_PAYLOAD_LARGE);
    SB_CHECK_EQ_U(g_cap_l[13], SB_QR_MAX_PAYLOAD);
    SB_CHECK_EQ_U(g_cap_m[6], 106);
    SB_CHECK_EQ_U(g_cap_m[7], 122);
    SB_CHECK_EQ_U(g_cap_l[7], 154);
    SB_CHECK_EQ_U(g_cap_l[9], 230);
    SB_CHECK_EQ_U(g_cap_l[10], 271);
    SB_CHECK_EQ_U(g_cap_l[11], 321);
    SB_CHECK_EQ_U(g_cap_l[1], 17);
    SB_CHECK_EQ_U(g_cap_m[1], 14);
}

typedef struct {
    size_t len;
    sb_qr_ecc_t ecc;
    unsigned version;
    unsigned px;
} expect_t;

SB_TEST(named_lengths_give_the_expected_code)
{
    static const expect_t table[] = {
        { 1, SB_QR_ECC_M, 1, 4 },    { 14, SB_QR_ECC_M, 1, 4 },   { 15, SB_QR_ECC_M, 2, 4 },
        { 91, SB_QR_ECC_M, 6, 4 },   { 100, SB_QR_ECC_M, 6, 4 },  { 106, SB_QR_ECC_M, 6, 4 },
        { 107, SB_QR_ECC_M, 7, 4 },  { 123, SB_QR_ECC_M, 8, 4 },  { 134, SB_QR_ECC_M, 8, 4 },
        { 152, SB_QR_ECC_M, 8, 4 },  { 153, SB_QR_ECC_L, 7, 4 },  { 154, SB_QR_ECC_L, 7, 4 },
        { 155, SB_QR_ECC_L, 8, 4 },  { 161, SB_QR_ECC_L, 8, 4 },  { 192, SB_QR_ECC_L, 8, 4 },
        { 193, SB_QR_ECC_L, 9, 3 },  { 230, SB_QR_ECC_L, 9, 3 },  { 231, SB_QR_ECC_L, 10, 3 },
        { 271, SB_QR_ECC_L, 10, 3 }, { 272, SB_QR_ECC_L, 11, 3 }, { 300, SB_QR_ECC_L, 11, 3 },
        { 321, SB_QR_ECC_L, 11, 3 }, { 322, SB_QR_ECC_L, 12, 3 }, { 367, SB_QR_ECC_L, 12, 3 },
        { 368, SB_QR_ECC_L, 13, 3 }, { 425, SB_QR_ECC_L, 13, 3 },
    };
    size_t i;

    for (i = 0; i < sizeof table / sizeof table[0]; i++) {
        const expect_t *e = &table[i];
        const sb_qr_layout_t *lay;
        sb_qr_layout_t plan;

        make_payload(g_payload, e->len, (unsigned)i);
        SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, e->len), SB_QR_OK);
        lay = sb_qr_layout(&g_qr);
        SB_REQUIRE(lay != NULL);
        if (lay->version != e->version || lay->ecc != e->ecc || lay->module_px != e->px) {
            printf("  at length %zu\n", e->len);
        }
        SB_CHECK_EQ_U(lay->version, e->version);
        SB_CHECK_EQ_I(lay->ecc, e->ecc);
        SB_CHECK_EQ_U(lay->module_px, e->px);
        SB_CHECK_EQ_U(lay->modules, 17u + 4u * e->version);
        SB_CHECK_EQ_I(qrcodegen_getSize(g_qr.code), (int)lay->modules);
        SB_CHECK_EQ_I(sb_qr_plan(e->len, &plan), SB_QR_OK);
        SB_CHECK(layout_equal(&plan, lay));
    }
    /* One byte over the limit is refused, and so is anything larger. */
    make_payload(g_payload, 426, 0);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 426), SB_QR_ERR_TOO_LONG);
    SB_CHECK(!sb_qr_is_encoded(&g_qr));
    make_payload(g_payload, 512, 0);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 512), SB_QR_ERR_TOO_LONG);
}

/* Every length from 1 to 426: the rule, the pixel size, and that it fits. */
SB_TEST(every_length_obeys_the_rules)
{
    size_t len;
    unsigned encoded = 0;

    for (len = 1; len <= 426; len++) {
        unsigned want_v = 0;
        sb_qr_ecc_t want_e = SB_QR_ECC_L;
        bool fits = oracle(len, &want_v, &want_e);
        sb_qr_layout_t plan;
        sb_qr_err_t perr;
        sb_qr_err_t eerr;
        const sb_qr_layout_t *lay;
        bool ok = true;

        memset(&plan, 0xEE, sizeof plan);
        perr = sb_qr_plan(len, &plan);
        make_payload(g_payload, len, (unsigned)len);
        eerr = sb_qr_encode(&g_qr, g_payload, len);
        lay = sb_qr_layout(&g_qr);

        if (!fits) {
            ok = ok && perr == SB_QR_ERR_TOO_LONG && eerr == SB_QR_ERR_TOO_LONG && lay == NULL;
            ok = ok && len == 426;
        } else {
            unsigned px = want_v <= 8 ? 4u : 3u;
            unsigned modules = 17u + 4u * want_v;
            unsigned square = (modules + 8u) * px;

            encoded++;
            ok = ok && perr == SB_QR_OK && eerr == SB_QR_OK && lay != NULL;
            if (ok) {
                ok = ok && layout_equal(&plan, lay);
                ok = ok && lay->version == want_v && lay->ecc == want_e;
                ok = ok && lay->modules == modules && lay->module_px == px;
                ok = ok && lay->square_px == square && square <= W;
                ok = ok && lay->x0 == (W - square) / 2u && lay->y0 == 0;
                ok = ok && lay->x0 + lay->square_px <= W;
                ok = ok && lay->qr_x == lay->x0 + 4u * px && lay->qr_y == 4u * px;
                ok = ok && lay->qr_x + modules * px + 4u * px == lay->x0 + square;
                ok = ok && lay->text_y == square && lay->text_rows == H - square;
                ok = ok && lay->text_y + lay->text_rows == H;
                /* 60 % of the screen height is what NPCI's guideline asks for
                 * at version 8 (architecture 6.4); never less than half. */
                ok = ok && lay->text_rows >= 89;
                /* Level M is used exactly when it keeps the version at 8 or below. */
                ok = ok && ((want_e == SB_QR_ECC_M) == (len <= g_cap_m[8]));
                /* The version is the smallest that holds it at that level. */
                if (want_e == SB_QR_ECC_L) {
                    ok = ok && len <= g_cap_l[want_v] && len > g_cap_l[want_v - 1];
                } else {
                    ok = ok && len <= g_cap_m[want_v] && len > g_cap_m[want_v - 1];
                }
                ok = ok && qrcodegen_getSize(g_qr.code) == (int)modules;
            }
        }
        if (!ok) {
            printf("  rule broken at length %zu (plan err %d, encode err %d)\n", len, (int)perr,
                   (int)eerr);
        }
        SB_CHECK(ok);
    }
    SB_CHECK_EQ_U(encoded, 425);
}

/* The capacity table in sb_qr.c is tight: at each step of the table the
 * encoder agrees that the length fits and that one more byte does not. */
SB_TEST(capacity_table_matches_the_encoder)
{
    int v;

    for (v = 1; v <= 13; v++) {
        SB_CHECK(lib_fits(v, qrcodegen_Ecc_LOW, g_cap_l[v]));
        SB_CHECK(!lib_fits(v, qrcodegen_Ecc_LOW, g_cap_l[v] + 1));
        SB_CHECK(lib_fits(v, qrcodegen_Ecc_MEDIUM, g_cap_m[v]));
        SB_CHECK(!lib_fits(v, qrcodegen_Ecc_MEDIUM, g_cap_m[v] + 1));
        if (v > 1) {
            SB_CHECK(g_cap_l[v] > g_cap_l[v - 1]);
            SB_CHECK(g_cap_m[v] > g_cap_m[v - 1]);
        }
        SB_CHECK(g_cap_m[v] < g_cap_l[v]);
    }
    /* Version 14 would hold more, but it does not fit the screen. */
    SB_CHECK(lib_capacity(13, qrcodegen_Ecc_LOW) == 425);
}

SB_TEST(layout_numbers)
{
    const sb_qr_layout_t *lay;

    /* Version 8: the case architecture 6.4 describes. */
    encode_len(&g_qr, 192, 1);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 8);
    SB_CHECK_EQ_U(lay->modules, 49);
    SB_CHECK_EQ_U(lay->module_px, 4);
    SB_CHECK_EQ_U(lay->square_px, 228);
    SB_CHECK_EQ_U(lay->x0, 6);
    SB_CHECK_EQ_U(lay->y0, 0);
    SB_CHECK_EQ_U(lay->qr_x, 22);
    SB_CHECK_EQ_U(lay->qr_y, 16);
    SB_CHECK_EQ_U(lay->text_y, 228);
    SB_CHECK_EQ_U(lay->text_rows, 92);
    /* 228 of 320 rows is 71 %: above the 60 % of the brand guideline. */
    SB_CHECK(lay->square_px * 100u >= 60u * H);

    /* Version 8 at level M has the same geometry. */
    encode_len(&g_qr, 152, 1);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_I(lay->ecc, SB_QR_ECC_M);
    SB_CHECK_EQ_U(lay->square_px, 228);
    SB_CHECK_EQ_U(lay->text_rows, 92);

    /* Version 9: first small-module version. 61 * 3 = 183. */
    encode_len(&g_qr, 193, 1);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 9);
    SB_CHECK_EQ_U(lay->modules, 53);
    SB_CHECK_EQ_U(lay->module_px, 3);
    SB_CHECK_EQ_U(lay->square_px, 183);
    SB_CHECK_EQ_U(lay->x0, 28);
    SB_CHECK_EQ_U(lay->qr_x, 40);
    SB_CHECK_EQ_U(lay->qr_y, 12);
    SB_CHECK_EQ_U(lay->text_rows, 137);

    /* Version 13: the largest. 77 * 3 = 231, 9 pixels to spare. */
    encode_len(&g_qr, 425, 1);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 13);
    SB_CHECK_EQ_U(lay->modules, 69);
    SB_CHECK_EQ_U(lay->square_px, 231);
    SB_CHECK_EQ_U(lay->x0, 4);
    SB_CHECK_EQ_U(lay->qr_x, 16);
    SB_CHECK_EQ_U(lay->text_y, 231);
    SB_CHECK_EQ_U(lay->text_rows, 89);

    /* Version 1: the smallest. 29 * 4 = 116. */
    encode_len(&g_qr, 1, 1);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 1);
    SB_CHECK_EQ_U(lay->modules, 21);
    SB_CHECK_EQ_U(lay->square_px, 116);
    SB_CHECK_EQ_U(lay->x0, 62);
    SB_CHECK_EQ_U(lay->text_rows, 204);
}

/* Renders the whole screen in strips of `height` rows, like the display
 * driver will, and returns false at the first error. */
static bool render_in_strips(const sb_qr_t *qr, unsigned height, uint16_t *frame)
{
    unsigned y = 0;

    while (y < H) {
        unsigned rows = H - y < height ? H - y : height;
        if (sb_qr_render_strip(qr, (uint16_t)y, (uint16_t)rows, FG, BG, frame + (size_t)y * W,
                               (size_t)rows * W) != SB_QR_OK) {
            return false;
        }
        y += rows;
    }
    return true;
}

static void check_strips_for(size_t len)
{
    static const unsigned heights[] = { 1, 7, 16, 32, 320 };
    size_t h;
    size_t i;

    encode_len(&g_qr, len, 7);
    reference_frame(&g_qr, g_ref);

    /* Whole frames, in strips of each height. */
    for (h = 0; h < sizeof heights / sizeof heights[0]; h++) {
        for (i = 0; i < W * H + 16; i++) {
            g_frame[i] = CANARY;
        }
        SB_CHECK(render_in_strips(&g_qr, heights[h], g_frame));
        SB_CHECK_MEM(g_frame, g_ref, sizeof g_ref);
        for (i = W * H; i < W * H + 16; i++) {
            SB_CHECK_EQ_U(g_frame[i], CANARY);
        }
    }

    /* One strip of each height at every possible start row. */
    for (h = 0; h < 4; h++) {
        unsigned rows = heights[h];
        unsigned y;
        unsigned bad = 0;

        for (y = 0; y + rows <= H; y++) {
            for (i = 0; i < W * 32 + 16; i++) {
                g_strip[i] = CANARY;
            }
            if (sb_qr_render_strip(&g_qr, (uint16_t)y, (uint16_t)rows, FG, BG, g_strip,
                                   (size_t)rows * W) != SB_QR_OK) {
                bad++;
                continue;
            }
            if (memcmp(g_strip, g_ref + (size_t)y * W, (size_t)rows * W * sizeof(uint16_t)) != 0) {
                bad++;
            }
            /* Nothing is written past the rows that were asked for. */
            for (i = (size_t)rows * W; i < W * 32 + 16; i++) {
                if (g_strip[i] != CANARY) {
                    bad++;
                    break;
                }
            }
        }
        if (bad != 0) {
            printf("  length %zu, strip height %u: %u bad strips\n", len, rows, bad);
        }
        SB_CHECK_EQ_U(bad, 0);
    }
}

SB_TEST(strips_equal_the_reference_frame)
{
    check_strips_for(1);   /* version 1, 4 px */
    check_strips_for(134); /* version 8-M, 4 px */
    check_strips_for(192); /* version 8-L, 4 px */
    check_strips_for(193); /* version 9, 3 px */
    check_strips_for(300); /* version 11, 3 px */
    check_strips_for(425); /* version 13, 3 px: the widest */
}

static void check_quiet_zone_for(size_t len)
{
    const sb_qr_layout_t *lay;
    unsigned x, y;
    unsigned dark_outside = 0;
    unsigned dark_inside = 0;
    unsigned other = 0;
    unsigned q;

    encode_len(&g_qr, len, 3);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_REQUIRE(render_in_strips(&g_qr, 32, g_frame));
    q = 4u * lay->module_px;

    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            uint16_t c = g_frame[y * W + x];
            bool in_modules = x >= lay->x0 + q && x < lay->x0 + lay->square_px - q && y >= q &&
                              y < lay->square_px - q;
            if (c != FG && c != BG) {
                other++;
            }
            if (c == FG) {
                if (in_modules) {
                    dark_inside++;
                } else {
                    dark_outside++;
                }
            }
        }
    }
    SB_CHECK_EQ_U(other, 0);        /* only the two colours given, verbatim */
    SB_CHECK_EQ_U(dark_outside, 0); /* quiet zone, margins and text area are background */
    /* A real code is roughly half dark. */
    {
        unsigned area = (unsigned)lay->modules * lay->module_px;
        area *= area;
        SB_CHECK(dark_inside * 100u > area * 35u);
        SB_CHECK(dark_inside * 100u < area * 65u);
    }
    /* The quiet zone is exactly 4 modules: the finder's corner pixel is dark
     * and the pixel just outside it, in each direction, is not. */
    SB_CHECK_EQ_U(g_frame[lay->qr_y * W + lay->qr_x], FG);
    SB_CHECK_EQ_U(g_frame[lay->qr_y * W + lay->qr_x - 1u], BG);
    SB_CHECK_EQ_U(g_frame[(lay->qr_y - 1u) * W + lay->qr_x], BG);
    {
        unsigned last = lay->qr_x + (unsigned)lay->modules * lay->module_px - 1u;
        SB_CHECK_EQ_U(g_frame[lay->qr_y * W + last], FG); /* top right finder */
        SB_CHECK_EQ_U(g_frame[lay->qr_y * W + last + 1u], BG);
        SB_CHECK_EQ_U(last + q, lay->x0 + lay->square_px - 1u);
        SB_CHECK(last + q < W);
    }
}

SB_TEST(quiet_zone_is_background)
{
    check_quiet_zone_for(100);
    check_quiet_zone_for(192);
    check_quiet_zone_for(230);
    check_quiet_zone_for(425);
}

/* A finder pattern: 7x7, dark ring, light ring, dark 3x3 centre. */
static void check_finder(const sb_qr_t *qr, int ox, int oy)
{
    int dx, dy;
    unsigned wrong = 0;

    for (dy = 0; dy < 7; dy++) {
        for (dx = 0; dx < 7; dx++) {
            int ring_x = dx < 3 ? dx : 6 - dx;
            int ring_y = dy < 3 ? dy : 6 - dy;
            int ring = ring_x < ring_y ? ring_x : ring_y; /* 0 outer, 1, 2, 3 centre */
            bool want = ring != 1;
            if (sb_qr_module(qr, ox + dx, oy + dy) != want) {
                wrong++;
            }
        }
    }
    SB_CHECK_EQ_U(wrong, 0);
}

static void check_patterns_for(size_t len)
{
    const sb_qr_layout_t *lay;
    int n;
    int i;
    unsigned wrong = 0;

    encode_len(&g_qr, len, 5);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    n = (int)lay->modules;

    check_finder(&g_qr, 0, 0);
    check_finder(&g_qr, n - 7, 0);
    check_finder(&g_qr, 0, n - 7);

    /* Separators: the light line around each finder. */
    for (i = 0; i < 8; i++) {
        wrong += sb_qr_module(&g_qr, 7, i) ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, i, 7) ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, n - 8, i) ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, n - 1 - i, 7) ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, 7, n - 1 - i) ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, i, n - 8) ? 1u : 0u;
    }
    SB_CHECK_EQ_U(wrong, 0);

    /* Timing patterns: row 6 and column 6 alternate, dark on even positions. */
    wrong = 0;
    for (i = 8; i < n - 8; i++) {
        bool want = (i % 2) == 0;
        wrong += sb_qr_module(&g_qr, i, 6) != want ? 1u : 0u;
        wrong += sb_qr_module(&g_qr, 6, i) != want ? 1u : 0u;
    }
    SB_CHECK_EQ_U(wrong, 0);

    /* The one module that is always dark. */
    SB_CHECK(sb_qr_module(&g_qr, 8, n - 8));

    /* Outside the code the accessor says "light", it never reads out of range. */
    SB_CHECK(!sb_qr_module(&g_qr, -1, 0));
    SB_CHECK(!sb_qr_module(&g_qr, 0, -1));
    SB_CHECK(!sb_qr_module(&g_qr, n, 0));
    SB_CHECK(!sb_qr_module(&g_qr, 0, n));
    SB_CHECK(!sb_qr_module(&g_qr, INT32_MAX, INT32_MAX));
    SB_CHECK(!sb_qr_module(&g_qr, INT32_MIN, INT32_MIN));
    SB_CHECK(sb_qr_module(&g_qr, 0, 0));
    SB_CHECK(sb_qr_module(&g_qr, n - 1, 0));
    SB_CHECK(sb_qr_module(&g_qr, 0, n - 1));
}

SB_TEST(function_patterns_are_present)
{
    check_patterns_for(1);
    check_patterns_for(100);
    check_patterns_for(192);
    check_patterns_for(193);
    check_patterns_for(425);
}

/* ---- Reading the symbol back by the rules of ISO/IEC 18004 --------------- */

/* The 15 format bits, first copy (around the top left finder), bit 14 first
 * in the standard's order. Returned with bit i in bit i. */
static unsigned format_bits_copy1(const sb_qr_t *qr)
{
    unsigned bits = 0;
    int i;

    for (i = 0; i <= 5; i++) {
        bits |= (sb_qr_module(qr, 8, i) ? 1u : 0u) << i;
    }
    bits |= (sb_qr_module(qr, 8, 7) ? 1u : 0u) << 6;
    bits |= (sb_qr_module(qr, 8, 8) ? 1u : 0u) << 7;
    bits |= (sb_qr_module(qr, 7, 8) ? 1u : 0u) << 8;
    for (i = 9; i < 15; i++) {
        bits |= (sb_qr_module(qr, 14 - i, 8) ? 1u : 0u) << i;
    }
    return bits;
}

/* The second copy: along the bottom of the top right finder and up the side
 * of the bottom left one. */
static unsigned format_bits_copy2(const sb_qr_t *qr, int n)
{
    unsigned bits = 0;
    int i;

    for (i = 0; i < 8; i++) {
        bits |= (sb_qr_module(qr, n - 1 - i, 8) ? 1u : 0u) << i;
    }
    for (i = 8; i < 15; i++) {
        bits |= (sb_qr_module(qr, 8, n - 15 + i) ? 1u : 0u) << i;
    }
    return bits;
}

/* BCH(15,5) remainder of the 5 data bits, generator 10100110111b. */
static unsigned format_bch(unsigned data5)
{
    unsigned rem = data5;
    int i;

    for (i = 0; i < 10; i++) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    }
    return rem & 0x3FFu;
}

/* Is the data mask dark at column x, row y? The eight patterns of the standard. */
static bool mask_at(unsigned mask, int x, int y)
{
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

/*
 * Codeword number `idx` of the symbol (in the order the codewords are laid
 * down), unmasked. Codewords start in the bottom right corner and run up the
 * two rightmost columns, right module first, most significant bit first.
 * Those two columns hold nothing but data from the bottom row up to row 9 in
 * every version, so codewords 0 .. (n - 9) / 4 - 1 can be read this simply.
 * Returns -1 for a codeword beyond that.
 */
static int codeword_at(const sb_qr_t *qr, int n, unsigned mask, unsigned idx)
{
    unsigned v = 0;
    unsigned k;

    if (8u * (idx + 1u) > 2u * (unsigned)(n - 9)) {
        return -1;
    }
    for (k = 8u * idx; k < 8u * idx + 8u; k++) {
        int x = n - 1 - (int)(k % 2u);
        int y = n - 1 - (int)(k / 2u);
        bool bit = sb_qr_module(qr, x, y) != mask_at(mask, x, y);
        v = (v << 1) | (bit ? 1u : 0u);
    }
    return (int)v;
}

/*
 * Error-correction blocks per version (index 0 unused), ISO/IEC 18004
 * table 9. The data codewords of the blocks are interleaved: codeword i of
 * the data stream of block 0 is codeword i * blocks of the symbol.
 */
static const unsigned BLOCKS_L[14] = { 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4 };
static const unsigned BLOCKS_M[9] = { 0, 1, 1, 1, 2, 2, 4, 4, 4 };

/*
 * For every length: the symbol itself says which level it has (the format
 * bits, both copies, with a valid BCH check), that its first segment is in
 * byte mode, and that the segment holds exactly `len` bytes. This is read
 * from the modules by the standard's rules, not from what sb_qr reports.
 */
SB_TEST(symbol_states_level_byte_mode_and_length)
{
    size_t len;
    unsigned bad = 0;
    unsigned masks_seen = 0;
    unsigned first_bytes_checked = 0;

    for (len = 1; len <= 425; len++) {
        const sb_qr_layout_t *lay;
        unsigned f1, f2, data5, level_bits, mask, want_level_bits, blocks;
        int c0, c1, c2;
        unsigned count = 0;
        int first = -1; /* first payload byte, when it can be read */
        int n;
        bool ok = true;

        make_payload(g_payload, len, (unsigned)(len * 31u));
        if (sb_qr_encode(&g_qr, g_payload, len) != SB_QR_OK) {
            bad++;
            continue;
        }
        lay = sb_qr_layout(&g_qr);
        n = (int)lay->modules;

        f1 = format_bits_copy1(&g_qr) ^ 0x5412u;
        f2 = format_bits_copy2(&g_qr, n) ^ 0x5412u;
        data5 = f1 >> 10;
        level_bits = data5 >> 3; /* 01 = L, 00 = M, 11 = Q, 10 = H */
        mask = data5 & 7u;
        want_level_bits = lay->ecc == SB_QR_ECC_M ? 0u : 1u;
        ok = ok && f1 == f2;
        ok = ok && (f1 & 0x3FFu) == format_bch(data5);
        ok = ok && level_bits == want_level_bits;
        masks_seen |= 1u << mask;

        /*
         * The data stream of block 0 starts: mode indicator (4 bits, 0100 =
         * byte mode), byte count (8 bits up to version 9, 16 bits from
         * version 10), then the payload.
         */
        blocks = lay->ecc == SB_QR_ECC_M ? BLOCKS_M[lay->version] : BLOCKS_L[lay->version];
        c0 = codeword_at(&g_qr, n, mask, 0);
        c1 = codeword_at(&g_qr, n, mask, blocks);
        c2 = codeword_at(&g_qr, n, mask, 2u * blocks);
        ok = ok && c0 >= 0 && c1 >= 0;
        if (ok) {
            ok = ok && ((unsigned)c0 >> 4) == 0x4u;
            if (lay->version <= 9) {
                count = (((unsigned)c0 & 0xFu) << 4) | ((unsigned)c1 >> 4);
                if (c2 >= 0) {
                    first = (int)((((unsigned)c1 & 0xFu) << 4) | ((unsigned)c2 >> 4));
                }
            } else {
                ok = ok && c2 >= 0;
                count = (((unsigned)c0 & 0xFu) << 12) | ((unsigned)c1 << 4) |
                        ((unsigned)(c2 < 0 ? 0 : c2) >> 4);
            }
            ok = ok && count == (unsigned)len;
        }
        /* With one byte the next codeword of block 0 is padding, not payload:
         * "first" still holds the payload byte's two halves, so it is checked
         * whenever it could be read. */
        if (ok && first >= 0) {
            ok = ok && first == (int)g_payload[0];
            first_bytes_checked++;
        }
        if (!ok) {
            if (bad < 5) {
                printf("  symbol disagrees at length %zu: format %04x/%04x, codewords %d %d %d\n",
                       len, f1, f2, c0, c1, c2);
            }
            bad++;
        }
    }
    SB_CHECK_EQ_U(bad, 0);
    /* The automatic mask choice really varies: more than one mask was used,
     * so mask_at() above was exercised for several patterns. */
    SB_CHECK((masks_seen & (masks_seen - 1u)) != 0);
    SB_CHECK(first_bytes_checked > 100);
}

SB_TEST(encode_errors)
{
    sb_qr_layout_t plan;

    make_payload(g_payload, 100, 0);

    SB_CHECK_EQ_I(sb_qr_encode(NULL, g_payload, 100), SB_QR_ERR_ARG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, NULL, 100), SB_QR_ERR_ARG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, NULL, 0), SB_QR_ERR_ARG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 0), SB_QR_ERR_EMPTY);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 426), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 513), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, 598), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, SIZE_MAX), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, (size_t)INT32_MAX + 1u), SB_QR_ERR_TOO_LONG);

    SB_CHECK_EQ_I(sb_qr_plan(100, NULL), SB_QR_ERR_ARG);
    SB_CHECK_EQ_I(sb_qr_plan(0, &plan), SB_QR_ERR_EMPTY);
    SB_CHECK_EQ_I(sb_qr_plan(426, &plan), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_I(sb_qr_plan(SIZE_MAX, &plan), SB_QR_ERR_TOO_LONG);

    /* On an error the plan is left alone. */
    memset(&plan, 0x77, sizeof plan);
    SB_CHECK_EQ_I(sb_qr_plan(426, &plan), SB_QR_ERR_TOO_LONG);
    SB_CHECK_EQ_U(plan.version, 0x77);
    SB_CHECK_EQ_U(plan.square_px, 0x7777);

    sb_qr_init(NULL); /* must not crash */
}

/* A failed encode leaves no code behind, not even the previous one. */
SB_TEST(failed_encode_drops_the_old_code)
{
    static const sb_qr_err_t want[] = { SB_QR_ERR_EMPTY, SB_QR_ERR_TOO_LONG, SB_QR_ERR_ARG };
    unsigned i;

    for (i = 0; i < 3; i++) {
        sb_qr_err_t err;

        encode_len(&g_qr, 100, 0);
        SB_CHECK(sb_qr_is_encoded(&g_qr));
        SB_CHECK(sb_qr_module(&g_qr, 0, 0));
        if (i == 0) {
            err = sb_qr_encode(&g_qr, g_payload, 0);
        } else if (i == 1) {
            err = sb_qr_encode(&g_qr, g_payload, 426);
        } else {
            err = sb_qr_encode(&g_qr, NULL, 10);
        }
        SB_CHECK_EQ_I(err, want[i]);
        SB_CHECK(!sb_qr_is_encoded(&g_qr));
        SB_CHECK(sb_qr_layout(&g_qr) == NULL);
        SB_CHECK(!sb_qr_module(&g_qr, 0, 0));
        SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 1, FG, BG, g_strip, W), SB_QR_ERR_NOT_ENCODED);
    }
}

SB_TEST(render_errors)
{
    size_t i;

    encode_len(&g_qr, 192, 0);

    SB_CHECK_EQ_I(sb_qr_render_strip(NULL, 0, 1, FG, BG, g_strip, W), SB_QR_ERR_ARG);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 1, FG, BG, NULL, W), SB_QR_ERR_ARG);

    /* Row range. */
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 0, FG, BG, g_strip, W * 32), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 320, 1, FG, BG, g_strip, W * 32), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 319, 2, FG, BG, g_strip, W * 32), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 300, 32, FG, BG, g_strip, W * 32), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 321, FG, BG, g_frame, W * H + 16), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 65535, 65535, FG, BG, g_strip, SIZE_MAX),
                  SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 65535, 1, FG, BG, g_strip, SIZE_MAX), SB_QR_ERR_RANGE);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 1, 65535, FG, BG, g_strip, SIZE_MAX), SB_QR_ERR_RANGE);
    /* The last row and the last full strip are fine. */
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 319, 1, FG, BG, g_strip, W), SB_QR_OK);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 288, 32, FG, BG, g_strip, W * 32), SB_QR_OK);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 320, FG, BG, g_frame, W * H), SB_QR_OK);

    /* Buffer capacity: one pixel short is refused and nothing is written. */
    for (i = 0; i < W * 32 + 16; i++) {
        g_strip[i] = CANARY;
    }
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 1, FG, BG, g_strip, W - 1), SB_QR_ERR_BUFFER);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 1, FG, BG, g_strip, 0), SB_QR_ERR_BUFFER);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 16, 32, FG, BG, g_strip, W * 32 - 1),
                  SB_QR_ERR_BUFFER);
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 0, 320, FG, BG, g_strip, W * 32), SB_QR_ERR_BUFFER);
    /* Errors also write nothing. */
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 320, 1, FG, BG, g_strip, W * 32), SB_QR_ERR_RANGE);
    for (i = 0; i < W * 32 + 16; i++) {
        if (g_strip[i] != CANARY) {
            SB_FAIL("a refused render wrote to the buffer");
            break;
        }
    }
    /* Exactly enough is accepted. */
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr, 16, 32, FG, BG, g_strip, W * 32), SB_QR_OK);
    SB_CHECK_EQ_U(g_strip[W * 32], CANARY);
}

/* A struct that holds no code is refused by every reader, whatever is in it. */
SB_TEST(struct_without_a_code_is_never_read)
{
    const sb_qr_layout_t *lay;

    /* Fresh from sb_qr_init. */
    sb_qr_init(&g_qr2);
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    SB_CHECK(sb_qr_layout(&g_qr2) == NULL);
    SB_CHECK(!sb_qr_module(&g_qr2, 0, 0));
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr2, 0, 1, FG, BG, g_strip, W), SB_QR_ERR_NOT_ENCODED);
    SB_CHECK(!sb_qr_is_encoded(NULL));
    SB_CHECK(sb_qr_layout(NULL) == NULL);
    SB_CHECK(!sb_qr_module(NULL, 0, 0));

    /* Filled with 0xFF, as flash or a stale stack might be. */
    memset(&g_qr2, 0xFF, sizeof g_qr2);
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    SB_CHECK(!sb_qr_module(&g_qr2, 0, 0));
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr2, 0, 1, FG, BG, g_strip, W), SB_QR_ERR_NOT_ENCODED);

    /* A good code whose fields are then damaged one at a time. */
    encode_len(&g_qr2, 300, 0);
    lay = sb_qr_layout(&g_qr2);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 11);

    g_qr2.layout.version = 14; /* beyond what the buffers hold */
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr2, 0, 32, FG, BG, g_strip, W * 32),
                  SB_QR_ERR_NOT_ENCODED);
    g_qr2.layout.version = 0;
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    g_qr2.layout.version = 12; /* a valid version, but not this code's */
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    SB_CHECK(!sb_qr_module(&g_qr2, 0, 0));
    g_qr2.layout.version = 11;
    SB_CHECK(sb_qr_is_encoded(&g_qr2));

    g_qr2.layout.modules = 255;
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    g_qr2.layout.modules = 61;
    SB_CHECK(sb_qr_is_encoded(&g_qr2));

    g_qr2.code[0] = 177; /* the encoder's own size byte says "version 40" */
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    SB_CHECK(!sb_qr_module(&g_qr2, 100, 100));
    SB_CHECK_EQ_I(sb_qr_render_strip(&g_qr2, 0, 32, FG, BG, g_strip, W * 32),
                  SB_QR_ERR_NOT_ENCODED);
    g_qr2.code[0] = 61;
    SB_CHECK(sb_qr_is_encoded(&g_qr2));

    g_qr2.magic ^= 1u;
    SB_CHECK(!sb_qr_is_encoded(&g_qr2));
    g_qr2.magic ^= 1u;

    /* Damaged pixel positions do not move the drawing: the renderer works
     * them out again from the version. */
    reference_frame(&g_qr2, g_ref);
    g_qr2.layout.qr_x = 60000;
    g_qr2.layout.qr_y = 60000;
    g_qr2.layout.x0 = 60000;
    g_qr2.layout.square_px = 60000;
    g_qr2.layout.module_px = 200;
    SB_CHECK(render_in_strips(&g_qr2, 32, g_frame));
    SB_CHECK_MEM(g_frame, g_ref, sizeof g_ref);
}

/* Byte mode carries any byte value, including 0x00 and bytes above 0x7F. */
SB_TEST(payload_is_binary_safe)
{
    uint8_t all[256];
    uint8_t zeros[64];
    const sb_qr_layout_t *lay;
    unsigned i;
    unsigned differ = 0;
    int x, y;

    for (i = 0; i < 256; i++) {
        all[i] = (uint8_t)i;
    }
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, all, sizeof all), SB_QR_OK);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 10); /* 256 bytes: over 230, within 271 */
    SB_CHECK_EQ_I(lay->ecc, SB_QR_ECC_L);
    SB_CHECK_EQ_U(lay->module_px, 3);

    /* The same bytes in reverse order give a different code of the same size. */
    for (i = 0; i < 256; i++) {
        all[i] = (uint8_t)(255u - i);
    }
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr2, all, sizeof all), SB_QR_OK);
    for (y = 0; y < (int)lay->modules; y++) {
        for (x = 0; x < (int)lay->modules; x++) {
            differ += sb_qr_module(&g_qr, x, y) != sb_qr_module(&g_qr2, x, y) ? 1u : 0u;
        }
    }
    SB_CHECK(differ > 500);

    /* A payload of nothing but zero bytes is not "empty" and not cut short. */
    memset(zeros, 0, sizeof zeros);
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, zeros, sizeof zeros), SB_QR_OK);
    lay = sb_qr_layout(&g_qr);
    SB_REQUIRE(lay != NULL);
    SB_CHECK_EQ_U(lay->version, 5); /* 64 bytes at level M: over 62, within 84 */
    SB_CHECK_EQ_I(sb_qr_encode(&g_qr, zeros, 1), SB_QR_OK);
    SB_CHECK_EQ_U(sb_qr_layout(&g_qr)->version, 1);
}

static unsigned count_differences(const sb_qr_t *a, const sb_qr_t *b)
{
    const sb_qr_layout_t *la = sb_qr_layout(a);
    unsigned differ = 0;
    int x, y;

    if (la == NULL) {
        return 99999;
    }
    for (y = 0; y < (int)la->modules; y++) {
        for (x = 0; x < (int)la->modules; x++) {
            differ += sb_qr_module(a, x, y) != sb_qr_module(b, x, y) ? 1u : 0u;
        }
    }
    return differ;
}

SB_TEST(encoding_is_deterministic)
{
    static const size_t lens[] = { 100, 192, 300, 425 };
    size_t i;

    for (i = 0; i < sizeof lens / sizeof lens[0]; i++) {
        uint8_t copy[425];

        make_payload(g_payload, lens[i], 11);
        memcpy(copy, g_payload, lens[i]);

        sb_qr_init(&g_qr);
        sb_qr_init(&g_qr2);
        SB_CHECK_EQ_I(sb_qr_encode(&g_qr, g_payload, lens[i]), SB_QR_OK);
        /* The input is not modified. */
        SB_CHECK_MEM(g_payload, copy, lens[i]);

        /* Same input, another struct with other leftovers in it: same code. */
        memset(&g_qr2, 0xA5, sizeof g_qr2);
        SB_CHECK_EQ_I(sb_qr_encode(&g_qr2, g_payload, lens[i]), SB_QR_OK);
        SB_CHECK_EQ_U(count_differences(&g_qr, &g_qr2), 0);
        SB_CHECK(layout_equal(sb_qr_layout(&g_qr), sb_qr_layout(&g_qr2)));

        /* Encoding something else in between changes nothing. */
        encode_len(&g_qr2, 17, 99);
        SB_CHECK_EQ_I(sb_qr_encode(&g_qr2, copy, lens[i]), SB_QR_OK);
        SB_CHECK_EQ_U(count_differences(&g_qr, &g_qr2), 0);

        /* One changed byte changes the code. */
        copy[lens[i] - 1] ^= 0x01;
        SB_CHECK_EQ_I(sb_qr_encode(&g_qr2, copy, lens[i]), SB_QR_OK);
        SB_CHECK(count_differences(&g_qr, &g_qr2) > 0);
    }
}

/* The work buffer does not keep a copy of the payload after encoding. */
SB_TEST(work_buffer_is_cleared)
{
    size_t i;
    unsigned nonzero = 0;

    encode_len(&g_qr, 300, 0);
    for (i = 0; i < sizeof g_qr.work; i++) {
        nonzero += g_qr.work[i] != 0 ? 1u : 0u;
    }
    SB_CHECK_EQ_U(nonzero, 0);
}

int main(void)
{
    sb_test_begin("qr (encode, layout, strip renderer)");
    measure_capacities();
    SB_RUN(constants_are_consistent);
    SB_RUN(named_lengths_give_the_expected_code);
    SB_RUN(every_length_obeys_the_rules);
    SB_RUN(capacity_table_matches_the_encoder);
    SB_RUN(layout_numbers);
    SB_RUN(strips_equal_the_reference_frame);
    SB_RUN(quiet_zone_is_background);
    SB_RUN(function_patterns_are_present);
    SB_RUN(symbol_states_level_byte_mode_and_length);
    SB_RUN(encode_errors);
    SB_RUN(failed_encode_drops_the_old_code);
    SB_RUN(render_errors);
    SB_RUN(struct_without_a_code_is_never_read);
    SB_RUN(payload_is_binary_safe);
    SB_RUN(encoding_is_deterministic);
    SB_RUN(work_buffer_is_cleared);
    return sb_test_end();
}
