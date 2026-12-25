/*
 * tool_ui_dump.c - helper program for py/test_ui_screens.py. Not a test.
 *
 * Usage: tool_ui_dump <screen> <out.ppm> [text]
 * Draws one screen exactly as the display driver does (strips of 32 rows)
 * and writes it as a binary PPM, 240 x 320. For "sale" and "sale-notice",
 * text is the upi string. "setup-join" also prints the Wi-Fi QR text.
 */
#include <stdio.h>
#include <string.h>

#include "sb_power.h"
#include "sb_ui.h"

static sb_ui_screen_t s;
static sb_ui_draw_t d;
static uint16_t strip[SB_UI_COLS * 32u];

static bool compose(const char *name, const char *text)
{
    static const uint8_t rnd[SB_SETUP_RANDOM_BYTES] = { 7, 1, 30, 12, 5, 9, 22, 17, 3, 28, 11, 19 };
    sb_ui_extra_t x = { 0 };
    sb_ui_info_t info = { "00112233aabbccdd", "0.1.0", "placeholder-1", "Shop-WiFi -61 dBm",
                          "1.5 A", "ready", "poweron" };
    sb_sale_view_t v;
    sb_menu_t m;
    sb_setup_t st;

    memset(&v, 0, sizeof v);
    v.online = true;
    v.payee = "Demo Kirana Store";
    v.min = 100;
    v.max = 10000000;
    v.upi = text;
    v.upi_len = text != NULL ? strlen(text) : 0u;
    v.seconds_left = 165;
    sb_menu_init(&m, 80, 0);
    m.update_ready = true;
    if (strcmp(name, "idle") == 0) {
        sb_ui_sale(&s, &v, &x);
    } else if (strcmp(name, "idle-busy") == 0) {
        memcpy(v.entry, "1,250.5", 8);
        v.online = false;
        v.hint = SB_SALE_HINT_TWO_DECIMALS;
        x.trouble = "Reconnecting...";
        x.warning = SB_POWER_WARNING_TEXT;
        x.dev_build = true;
        sb_ui_sale(&s, &v, &x);
    } else {
        v.amount = 125050;
        memcpy(v.amount_text, "1,250.50", 9);
        if (strcmp(name, "sale") == 0) {
            v.state = SB_SALE_SHOWING;
            sb_ui_sale(&s, &v, &x);
        } else if (strcmp(name, "sale-notice") == 0) {
            v.state = SB_SALE_SHOWING;
            v.notice = SB_SALE_SAY_LATE_PAYMENT;
            v.notice_amount = 4000;
            memcpy(v.notice_amount_text, "40.00", 6);
            sb_ui_sale(&s, &v, &x);
        } else if (strcmp(name, "checking") == 0) {
            v.state = SB_SALE_CHECKING;
            sb_ui_sale(&s, &v, &x);
        } else if (strcmp(name, "paid") == 0) {
            v.state = SB_SALE_PAID;
            sb_ui_sale(&s, &v, &x);
        } else if (strcmp(name, "error") == 0) {
            v.state = SB_SALE_ERROR;
            v.error = SB_SALE_ERR_UNREACHABLE;
            sb_ui_sale(&s, &v, &x);
        } else if (strcmp(name, "menu") == 0) {
            sb_menu_open(&m, 0);
            sb_ui_menu(&s, &m, &info, "0.2.0");
        } else if (strcmp(name, "menu-info") == 0) {
            m.page = SB_MENU_INFO;
            sb_ui_menu(&s, &m, &info, "0.2.0");
        } else if (strcmp(name, "menu-language") == 0) {
            m.page = SB_MENU_LANGUAGE;
            sb_ui_menu(&s, &m, &info, "0.2.0");
        } else if (strcmp(name, "setup-join") == 0) {
            char qr[SB_SETUP_QR_SIZE];

            sb_setup_open(&st, "00112233aabbccdd", rnd, false, 0);
            sb_ui_setup(&s, &st, "http://192.168.4.1/");
            if (sb_setup_wifi_qr(&st, qr, sizeof qr)) {
                puts(qr);
            }
        } else if (strcmp(name, "setup-page") == 0) {
            sb_setup_open(&st, "00112233aabbccdd", rnd, false, 0);
            sb_setup_on_phone(&st, true, 0);
            sb_ui_setup(&s, &st, "http://192.168.4.1/");
        } else {
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    FILE *f;
    unsigned y;
    unsigned i;

    if (argc < 3 || !compose(argv[1], argc > 3 ? argv[3] : NULL) || !sb_ui_begin(&d, &s)) {
        fprintf(stderr, "usage: tool_ui_dump <screen> <out.ppm> [upi string]\n");
        return 2;
    }
    f = fopen(argv[2], "wb");
    if (f == NULL) {
        perror(argv[2]);
        return 2;
    }
    (void)fprintf(f, "P6\n%u %u\n255\n", SB_UI_COLS, SB_UI_ROWS);
    for (y = 0; y < SB_UI_ROWS; y += 32u) {
        if (!sb_ui_strip(&d, &s, (uint16_t)y, 32, strip, sizeof strip / sizeof strip[0])) {
            (void)fclose(f);
            return 2;
        }
        for (i = 0; i < SB_UI_COLS * 32u; i++) {
            uint16_t v = SB_UI_SWAP(strip[i]);

            (void)fputc((v >> 11) * 255 / 31, f);
            (void)fputc(((v >> 5) & 63) * 255 / 63, f);
            (void)fputc((v & 31) * 255 / 31, f);
        }
    }
    return fclose(f) == 0 ? 0 : 2;
}
