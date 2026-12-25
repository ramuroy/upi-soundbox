/* sb_ui.c - see sb_ui.h. */
#include "sb_ui.h"

#include <string.h>

/* ---- building blocks ------------------------------------------------ */

void sb_ui_clear(sb_ui_screen_t *s, uint16_t bg)
{
    memset(s, 0, sizeof *s);
    s->bg = bg;
}

/* Copy text, at most max_chars characters, replacing what has no glyph. */
static void clean_copy(char *dst, size_t cap, const char *src, size_t len, size_t max_chars)
{
    size_t at = 0;
    size_t n = 0;
    size_t chars = 0;
    uint32_t cp;

    while (at < len && chars < max_chars) {
        size_t used = sb_font_utf8_next(src + at, len - at, &cp);

        if (sb_font_glyph(SB_FONT_8X16, cp) == NULL) {
            if (n + 1u >= cap) {
                break;
            }
            dst[n++] = '?';
        } else {
            if (n + used >= cap) {
                break;
            }
            memcpy(dst + n, src + at, used);
            n += used;
        }
        at += used;
        chars++;
    }
    dst[n] = '\0';
}

static bool put_line(sb_ui_screen_t *s, uint16_t y, sb_font_t font, sb_ui_align_t align,
                     uint16_t fg, const char *text, size_t len)
{
    sb_ui_line_t *l;
    size_t chars;
    int f = (int)font;

    if (s->line_count >= SB_UI_MAX_LINES || (unsigned)font >= (unsigned)SB_FONT_COUNT) {
        return false;
    }
    l = &s->line[s->line_count];
    clean_copy(l->text, sizeof l->text, text, len, SB_UI_TEXT_CHARS);
    chars = sb_font_text_chars(l->text);
    while (f > (int)SB_FONT_6X12 && chars * sb_font_faces[f].width > SB_UI_COLS) {
        f--;
    }
    l->font = (uint8_t)f;
    l->align = (uint8_t)align;
    l->y = y;
    l->fg = fg;
    s->line_count++;
    return true;
}

bool sb_ui_text(sb_ui_screen_t *s, uint16_t y, sb_font_t font, sb_ui_align_t align, uint16_t fg,
                const char *text)
{
    return text != NULL && put_line(s, y, font, align, fg, text, strlen(text));
}

bool sb_ui_band(sb_ui_screen_t *s, uint16_t y, uint16_t rows, uint16_t colour)
{
    if (s->band_count >= SB_UI_MAX_BANDS) {
        return false;
    }
    s->band[s->band_count].y = y;
    s->band[s->band_count].rows = rows;
    s->band[s->band_count].colour = colour;
    s->band_count++;
    return true;
}

uint16_t sb_ui_wrapped(sb_ui_screen_t *s, uint16_t y, sb_font_t font, uint16_t fg,
                       const char *text, uint8_t max_lines)
{
    const sb_font_face_t *face = &sb_font_faces[font];
    size_t room = SB_UI_COLS / face->width;
    size_t len = text == NULL ? 0u : strlen(text);
    size_t at = 0;

    while (at < len && max_lines > 0u) {
        size_t end = at;       /* bytes taken */
        size_t last_space = 0; /* a place to break, 0 when there is none */
        size_t chars = 0;
        uint32_t cp;

        while (at < len && text[at] == ' ') {
            at++;
        }
        end = at;
        while (end < len && chars < room) {
            end += sb_font_utf8_next(text + end, len - end, &cp);
            chars++;
            if (end < len && text[end] == ' ') {
                last_space = end;
            }
        }
        if (end < len && last_space > at) {
            end = last_space;
        }
        if (end > at && !put_line(s, y, font, SB_UI_CENTRE, fg, text + at, end - at)) {
            break;
        }
        y = (uint16_t)(y + face->height + 2u);
        at = end;
        max_lines--;
    }
    return y;
}

/* ---- small string helpers ------------------------------------------- */

static void add(char *out, size_t cap, const char *text)
{
    size_t at = strlen(out);
    size_t len = text == NULL ? 0u : strlen(text);

    if (len >= cap - at) {
        len = cap - at - 1u;
    }
    if (len > 0u) {
        memcpy(out + at, text, len);
    }
    out[at + len] = '\0';
}

static void add_number(char *out, size_t cap, uint32_t v, unsigned min_digits)
{
    char digits[11];
    unsigned n = 0;
    unsigned at = sizeof digits - 1u;

    digits[at] = '\0';
    do {
        digits[--at] = (char)('0' + v % 10u);
        v /= 10u;
        n++;
    } while ((v > 0u || n < min_digits) && at > 0u);
    add(out, cap, digits + at);
}

/* "₹1,250.00", or "TEST ₹1,250.00" when no real money moves. The mark is part
 * of the amount, so that no screen can show the one without the other. */
static void rupees(char *out, size_t cap, const char *amount, bool test)
{
    out[0] = '\0';
    add(out, cap, test ? "TEST " SB_FONT_RUPEE_UTF8 : SB_FONT_RUPEE_UTF8);
    add(out, cap, amount);
}

/* ---- the sale screens ----------------------------------------------- */

/* The line at the bottom of every screen that has room for it. */
static void footer(sb_ui_screen_t *s, const sb_ui_extra_t *x)
{
    if (x->dev_build) {
        (void)sb_ui_band(s, 302u, 18u, SB_UI_RED);
        (void)sb_ui_text(s, 303u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_WHITE,
                         "DEV BUILD: KEY NOT PROTECTED");
    }
    if (x->warning != NULL) {
        (void)sb_ui_band(s, 264u, 36u, SB_UI_AMBER);
        (void)sb_ui_wrapped(s, 265u, SB_FONT_8X16, SB_UI_BLACK, x->warning, 2u);
    }
}

#define NOTICE_ROWS 54u /* 16 + 24 + 12, and a border */

/* Up to three lines over whatever is below: something the shopkeeper must see
 * now. Green is for a payment that has just come in, not for a repeat. */
static void notice(sb_ui_screen_t *s, const sb_sale_view_t *v, uint16_t y)
{
    char text[SB_UI_TEXT_SIZE];
    bool good = v->notice == SB_SALE_SAY_PAYMENT || v->notice == SB_SALE_SAY_LATE_PAYMENT;

    if (v->notice == SB_SALE_SAY_NONE) {
        return;
    }
    (void)sb_ui_band(s, y, NOTICE_ROWS,
                     good ? SB_UI_GREEN : v->notice == SB_SALE_SAY_LAST ? SB_UI_BLUE : SB_UI_RED);
    (void)sb_ui_text(s, (uint16_t)(y + 1u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_WHITE,
                     sb_sale_notice_text(v->notice));
    if (v->notice_amount > 0u) {
        rupees(text, sizeof text, v->notice_amount_text, v->test);
        (void)sb_ui_text(s, (uint16_t)(y + 17u), SB_FONT_12X24, SB_UI_CENTRE, SB_UI_WHITE, text);
    }
    text[0] = '\0';
    if (v->notice_waits) {
        add(text, sizeof text, v->notice_silent ? "No sound. Enter: seen" : "Enter: seen");
        if (v->notice_more > 0u) {
            add(text, sizeof text, ", ");
            add_number(text, sizeof text, v->notice_more, 1u);
            add(text, sizeof text, " more");
        }
    } else {
        add(text, sizeof text, v->notice_ago);
    }
    (void)sb_ui_text(s, (uint16_t)(y + 41u), SB_FONT_6X12, SB_UI_CENTRE, SB_UI_WHITE, text);
}

static void sale_idle(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *x)
{
    char text[SB_UI_TEXT_SIZE];
    char low[SB_AMOUNT_FORMAT_SIZE];
    char high[SB_AMOUNT_FORMAT_SIZE];

    sb_ui_clear(s, SB_UI_WHITE);
    (void)sb_ui_band(s, 0u, 28u, v->test ? SB_UI_AMBER : SB_UI_BLUE);
    (void)sb_ui_text(s, 6u, SB_FONT_8X16, SB_UI_CENTRE, v->test ? SB_UI_BLACK : SB_UI_WHITE,
                     v->test ? "TEST: no real money"
                     : v->payee != NULL && v->payee[0] != '\0' ? v->payee : "UPI Soundbox");
    if (x->trouble != NULL) {
        (void)sb_ui_text(s, 34u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED, x->trouble);
    }
    (void)sb_ui_text(s, 62u, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_GREY,
                     sb_sale_state_text(SB_SALE_IDLE));
    rupees(text, sizeof text, v->entry[0] != '\0' ? v->entry : "0", false);
    (void)sb_ui_text(s, 98u, SB_FONT_16X32, SB_UI_CENTRE,
                     v->entry[0] != '\0' ? SB_UI_BLACK : SB_UI_GREY, text);
    if (v->hint != SB_SALE_HINT_NONE) {
        (void)sb_ui_text(s, 140u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED,
                         sb_sale_hint_text(v->hint));
    }
    if (v->hint == SB_SALE_HINT_TOO_LOW || v->hint == SB_SALE_HINT_TOO_HIGH) {
        (void)sb_amount_format(v->min, low, sizeof low);
        (void)sb_amount_format(v->max, high, sizeof high);
        text[0] = '\0';
        add(text, sizeof text, low);
        add(text, sizeof text, " to ");
        add(text, sizeof text, high);
        (void)sb_ui_text(s, 160u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY, text);
    }
    if (v->notice != SB_SALE_SAY_NONE) {
        notice(s, v, 190u);
    } else {
        (void)sb_ui_text(s, 196u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY, "Enter: show QR");
        (void)sb_ui_text(s, 216u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY,
                         x->update_ready ? "Menu: update available" : "Menu: settings");
    }
    footer(s, x);
}

static void sale_showing(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *x)
{
    char text[SB_UI_TEXT_SIZE];
    sb_qr_layout_t lay;
    uint16_t y;

    sb_ui_clear(s, SB_UI_WHITE);
    if (v->upi == NULL || v->upi_len > SB_QR_MAX_PAYLOAD ||
        sb_qr_plan(v->upi_len, &lay) != SB_QR_OK) {
        /* sb_sale refuses such a sale before it gets here. */
        (void)sb_ui_text(s, 100u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED,
                         sb_sale_error_text(SB_SALE_ERR_QR_TOO_LONG));
        return;
    }
    memcpy(s->qr, v->upi, v->upi_len);
    s->qr_len = (uint16_t)v->upi_len;
    y = lay.text_y;

    rupees(text, sizeof text, v->amount_text, v->test);
    (void)sb_ui_text(s, y, SB_FONT_16X32, SB_UI_CENTRE, v->test ? SB_UI_RED : SB_UI_BLACK, text);
    if (v->notice != SB_SALE_SAY_NONE) {
        notice(s, v, (uint16_t)(y + 33u)); /* the longest code ends at row 231 */
        return;
    }
    (void)sb_ui_text(s, (uint16_t)(y + 33u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLACK, v->payee);
    (void)sb_ui_text(s, (uint16_t)(y + 50u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLUE,
                     SB_SALE_TEXT_SCAN);
    if (v->cancelling) {
        (void)sb_ui_text(s, (uint16_t)(y + 70u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED,
                         SB_SALE_TEXT_CANCELLING);
    } else if (!v->online) {
        (void)sb_ui_text(s, (uint16_t)(y + 70u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED,
                         x->trouble != NULL ? x->trouble : SB_SALE_TEXT_RECONNECTING);
    } else {
        text[0] = '\0';
        add_number(text, sizeof text, v->seconds_left / 60u, 1u);
        add(text, sizeof text, ":");
        add_number(text, sizeof text, v->seconds_left % 60u, 2u);
        add(text, sizeof text, " left");
        (void)sb_ui_text(s, (uint16_t)(y + 70u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY, text);
    }
}

/* One big word or two, an amount, and a line saying what to do. */
static void sale_plain(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *x,
                       uint16_t colour, const char *title, const char *under)
{
    char text[SB_UI_TEXT_SIZE];
    bool light = colour == SB_UI_WHITE;
    uint16_t fg = light || colour == SB_UI_AMBER ? SB_UI_BLACK : SB_UI_WHITE;
    uint16_t y;

    sb_ui_clear(s, colour);
    if (v->amount > 0u) {
        rupees(text, sizeof text, v->amount_text, v->test);
        (void)sb_ui_text(s, 60u, SB_FONT_16X32, SB_UI_CENTRE, fg, text);
    }
    y = sb_ui_wrapped(s, 110u, SB_FONT_12X24, fg, title, 3u);
    (void)sb_ui_wrapped(s, (uint16_t)(y + 4u), SB_FONT_8X16, fg, under, 2u);
    if (light && !v->online) {
        (void)sb_ui_text(s, 34u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_RED,
                         x->trouble != NULL ? x->trouble : SB_SALE_TEXT_RECONNECTING);
    }
    if (v->notice != SB_SALE_SAY_NONE) {
        notice(s, v, 216u);
    } else if (light) {
        footer(s, x);
    }
}

/* The PAID screen: why it is late, why it was silent, why it stays. */
static void sale_paid(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *x)
{
    char under[SB_UI_TEXT_SIZE] = "";

    if (v->late) {
        add(under, sizeof under, sb_sale_notice_text(SB_SALE_SAY_LATE_PAYMENT));
        add(under, sizeof under, v->paid_waits ? ". " : "");
    }
    if (v->paid_waits) {
        add(under, sizeof under, v->paid_silent ? "No sound. Press any key" : "Press any key");
    }
    sale_plain(s, v, x, SB_UI_GREEN, sb_sale_state_text(v->state), under);
}

void sb_ui_sale(sb_ui_screen_t *s, const sb_sale_view_t *v, const sb_ui_extra_t *x)
{
    switch (v->state) {
    case SB_SALE_REQUESTING:
        sale_plain(s, v, x, SB_UI_WHITE, sb_sale_state_text(v->state), "");
        break;
    case SB_SALE_SHOWING:
        sale_showing(s, v, x);
        break;
    case SB_SALE_CHECKING:
        sale_plain(s, v, x, SB_UI_WHITE,
                   v->cancelling ? SB_SALE_TEXT_CANCELLING : sb_sale_state_text(v->state),
                   "Do not ask the customer to pay again yet");
        break;
    case SB_SALE_PAID:
        sale_paid(s, v, x);
        break;
    case SB_SALE_CLOSED:
        if (v->end == SB_SALE_END_UNKNOWN) {
            /* Not grey like "Not paid": the customer may have paid. */
            sale_plain(s, v, x, SB_UI_AMBER, sb_sale_end_text(v->end),
                       "Check before you ask again. Press any key");
        } else {
            sale_plain(s, v, x, SB_UI_GREY, sb_sale_end_text(v->end), "");
        }
        break;
    case SB_SALE_ERROR:
        sale_plain(s, v, x, SB_UI_RED, sb_sale_error_text(v->error), "Press any key");
        break;
    case SB_SALE_IDLE:
    default:
        sale_idle(s, v, x);
        break;
    }
}

/* ---- menu, set-up, messages ----------------------------------------- */

static void title_bar(sb_ui_screen_t *s, const char *title)
{
    sb_ui_clear(s, SB_UI_WHITE);
    (void)sb_ui_band(s, 0u, 36u, SB_UI_BLUE);
    (void)sb_ui_text(s, 6u, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_WHITE, title);
}

static void info_line(sb_ui_screen_t *s, uint16_t *y, const char *name, const char *value)
{
    char text[SB_UI_TEXT_SIZE];

    if (value == NULL) {
        return;
    }
    text[0] = '\0';
    add(text, sizeof text, " ");
    add(text, sizeof text, name);
    add(text, sizeof text, value);
    if (sb_ui_text(s, *y, SB_FONT_8X16, SB_UI_LEFT, SB_UI_BLACK, text)) {
        *y = (uint16_t)(*y + 26u);
    }
}

void sb_ui_menu(sb_ui_screen_t *s, const sb_menu_t *m, const sb_ui_info_t *info,
                const char *update_version)
{
    char text[SB_UI_TEXT_SIZE];
    uint16_t y = 56u;
    unsigned i;

    switch (m->page) {
    case SB_MENU_VOLUME:
        title_bar(s, "Volume");
        text[0] = '\0';
        add_number(text, sizeof text, m->volume_pct, 1u);
        add(text, sizeof text, " %");
        (void)sb_ui_text(s, 90u, SB_FONT_16X32, SB_UI_CENTRE, SB_UI_BLACK, text);
        (void)sb_ui_text(s, 150u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLACK, "2 louder   8 quieter");
        break;
    case SB_MENU_LANGUAGE:
        title_bar(s, "Language");
        for (i = 0; i < (unsigned)SB_MENU_LANG_COUNT; i++) {
            text[0] = '\0';
            add(text, sizeof text, " ");
            add_number(text, sizeof text, i + 1u, 1u);
            add(text, sizeof text, i == (unsigned)m->lang ? " > " : "   ");
            add(text, sizeof text, sb_menu_lang_text((sb_menu_lang_t)i));
            (void)sb_ui_text(s, y, SB_FONT_12X24, SB_UI_LEFT,
                             i == (unsigned)m->lang ? SB_UI_BLUE : SB_UI_BLACK, text);
            y = (uint16_t)(y + 34u);
        }
        break;
    case SB_MENU_WIFI:
        title_bar(s, "Wi-Fi set-up");
        y = sb_ui_wrapped(s, 70u, SB_FONT_8X16, SB_UI_BLACK,
                          "The device leaves its network until set-up is finished. No sale can be "
                          "made meanwhile.", 5u);
        (void)sb_ui_text(s, (uint16_t)(y + 16u), SB_FONT_12X24, SB_UI_CENTRE, SB_UI_BLUE,
                         "Enter: start");
        break;
    case SB_MENU_INFO:
        title_bar(s, "Device");
        if (info != NULL) {
            info_line(s, &y, "ID ", info->device_id);
            info_line(s, &y, "Firmware ", info->fw);
            info_line(s, &y, "Voice ", info->voice);
            info_line(s, &y, "Wi-Fi ", info->network);
            info_line(s, &y, "Server ", info->link);
            info_line(s, &y, "USB power ", info->power);
            info_line(s, &y, "Last start ", info->reset);
        }
        break;
    case SB_MENU_UPDATE:
        title_bar(s, "Update");
        (void)sb_ui_text(s, 70u, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_BLACK,
                         update_version != NULL ? update_version : "");
        y = sb_ui_wrapped(s, 108u, SB_FONT_8X16, SB_UI_BLACK,
                          "Takes a few minutes. No sale can be made meanwhile. Keep the power "
                          "connected.", 5u);
        (void)sb_ui_text(s, (uint16_t)(y + 16u), SB_FONT_12X24, SB_UI_CENTRE, SB_UI_BLUE,
                         "Enter: install");
        break;
    case SB_MENU_TOP:
    case SB_MENU_CLOSED:
    default:
        title_bar(s, "Menu");
        (void)sb_ui_text(s, 56u, SB_FONT_12X24, SB_UI_LEFT, SB_UI_BLACK, " 1 Volume");
        (void)sb_ui_text(s, 90u, SB_FONT_12X24, SB_UI_LEFT, SB_UI_BLACK, " 2 Language");
        (void)sb_ui_text(s, 124u, SB_FONT_12X24, SB_UI_LEFT, SB_UI_BLACK, " 3 Wi-Fi set-up");
        (void)sb_ui_text(s, 158u, SB_FONT_12X24, SB_UI_LEFT, SB_UI_BLACK, " 4 Device info");
        if (m->update_ready) {
            (void)sb_ui_text(s, 192u, SB_FONT_12X24, SB_UI_LEFT, SB_UI_BLUE, " 5 Install update");
        }
        break;
    }
    (void)sb_ui_text(s, 296u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY, "Cancel: back");
}

static void set_qr(sb_ui_screen_t *s, const char *text)
{
    size_t len = strlen(text);

    if (len <= SB_QR_MAX_PAYLOAD) {
        memcpy(s->qr, text, len);
        s->qr_len = (uint16_t)len;
    }
}

void sb_ui_setup(sb_ui_screen_t *s, const sb_setup_t *setup, const char *page_url)
{
    char text[SB_SETUP_QR_SIZE];
    sb_qr_layout_t lay;
    uint16_t y = 232u;

    switch (setup->step) {
    case SB_SETUP_JOIN_AP:
        sb_ui_clear(s, SB_UI_WHITE);
        if (sb_setup_wifi_qr(setup, text, sizeof text)) {
            set_qr(s, text);
            if (sb_qr_plan(s->qr_len, &lay) == SB_QR_OK) {
                y = lay.text_y;
            }
        }
        (void)sb_ui_text(s, y, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_BLUE, "1. Scan to join");
        (void)sb_ui_text(s, (uint16_t)(y + 30u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLACK,
                         setup->ap_ssid);
        (void)sb_ui_text(s, (uint16_t)(y + 50u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLACK,
                         setup->ap_pass);
        break;
    case SB_SETUP_OPEN_PAGE:
        sb_ui_clear(s, SB_UI_WHITE);
        set_qr(s, page_url);
        if (sb_qr_plan(s->qr_len, &lay) == SB_QR_OK) {
            y = lay.text_y;
        }
        (void)sb_ui_text(s, y, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_BLUE, "2. Scan again");
        (void)sb_ui_text(s, (uint16_t)(y + 30u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_BLACK, page_url);
        (void)sb_ui_text(s, (uint16_t)(y + 50u), SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY,
                         "and pick the shop's Wi-Fi");
        break;
    case SB_SETUP_TRYING:
        sb_ui_message(s, SB_UI_BLUE, "Wi-Fi set-up", "Joining the network...");
        break;
    case SB_SETUP_CHECKING:
        sb_ui_message(s, SB_UI_BLUE, "Wi-Fi set-up", "Joined. Contacting the server...");
        break;
    case SB_SETUP_FAILED:
        sb_ui_message(s, SB_UI_RED, "Wi-Fi set-up", sb_setup_why_text(setup->why));
        (void)sb_ui_wrapped(s, 200u, SB_FONT_8X16, SB_UI_BLACK,
                            "Go back to the page on your phone and try again.", 3u);
        break;
    case SB_SETUP_DONE:
    case SB_SETUP_OFF:
    default:
        sb_ui_message(s, SB_UI_GREEN, "Wi-Fi set-up", "Connected");
        break;
    }
    if (setup->from_menu) {
        (void)sb_ui_text(s, 302u, SB_FONT_8X16, SB_UI_CENTRE, SB_UI_GREY, "Cancel: stop");
    }
}

void sb_ui_message(sb_ui_screen_t *s, uint16_t band_colour, const char *title, const char *text)
{
    sb_ui_clear(s, SB_UI_WHITE);
    (void)sb_ui_band(s, 0u, 36u, band_colour);
    (void)sb_ui_text(s, 6u, SB_FONT_12X24, SB_UI_CENTRE, SB_UI_WHITE, title);
    (void)sb_ui_wrapped(s, 110u, SB_FONT_12X24, SB_UI_BLACK, text, 4u);
}

/* ---- drawing -------------------------------------------------------- */

bool sb_ui_begin(sb_ui_draw_t *d, const sb_ui_screen_t *s)
{
    d->qr_ok = false;
    if (s->qr_len == 0u) {
        sb_qr_init(&d->qr);
        return true;
    }
    if (s->qr_len > SB_QR_MAX_PAYLOAD) {
        return false;
    }
    d->qr_ok = sb_qr_encode(&d->qr, (const uint8_t *)s->qr, s->qr_len) == SB_QR_OK;
    return d->qr_ok;
}

static void draw_line(const sb_ui_line_t *l, uint16_t y, uint16_t rows, uint16_t *buf)
{
    const sb_font_face_t *f;
    size_t len = strlen(l->text);
    size_t at = 0;
    size_t width;
    uint32_t x;
    uint32_t from;
    uint32_t to;

    if (l->font >= (uint8_t)SB_FONT_COUNT) {
        return;
    }
    f = &sb_font_faces[l->font];
    from = l->y > y ? l->y : y;
    to = (uint32_t)l->y + f->height;
    if (to > (uint32_t)y + rows) {
        to = (uint32_t)y + rows;
    }
    if (from >= to) {
        return;
    }
    width = sb_font_text_chars(l->text) * f->width;
    x = 0;
    if (width < SB_UI_COLS) {
        if (l->align == (uint8_t)SB_UI_CENTRE) {
            x = (uint32_t)(SB_UI_COLS - width) / 2u;
        } else if (l->align == (uint8_t)SB_UI_RIGHT) {
            x = (uint32_t)(SB_UI_COLS - width);
        }
    }
    while (at < len && x + f->width <= SB_UI_COLS) {
        const uint8_t *g;
        uint32_t cp;
        uint32_t row;

        at += sb_font_utf8_next(l->text + at, len - at, &cp);
        g = sb_font_glyph((sb_font_t)l->font, cp);
        for (row = from; g != NULL && row < to; row++) {
            const uint8_t *bits = g + (row - l->y) * f->row_bytes;
            uint16_t *px = buf + (row - y) * SB_UI_COLS + x;
            uint32_t c;

            for (c = 0; c < f->width; c++) {
                if ((bits[c >> 3] & (0x80u >> (c & 7u))) != 0u) {
                    px[c] = l->fg;
                }
            }
        }
        x += f->width;
    }
}

bool sb_ui_strip(const sb_ui_draw_t *d, const sb_ui_screen_t *s, uint16_t y, uint16_t rows,
                 uint16_t *buf, size_t cap_pixels)
{
    size_t i;
    size_t n = (size_t)rows * SB_UI_COLS;

    if (rows == 0u || (uint32_t)y + rows > SB_UI_ROWS || cap_pixels < n || buf == NULL) {
        return false;
    }
    if (s->qr_len > 0u && d->qr_ok) {
        /* Black on white whatever the screen's colour: it must scan. The QR
         * screens are white, so the rows below the square match too. */
        (void)sb_qr_render_strip(&d->qr, y, rows, SB_UI_BLACK, SB_UI_WHITE, buf, cap_pixels);
    } else {
        for (i = 0; i < n; i++) {
            buf[i] = s->bg;
        }
    }
    for (i = 0; i < s->band_count && i < SB_UI_MAX_BANDS; i++) {
        uint32_t from = s->band[i].y > y ? s->band[i].y : y;
        uint32_t to = (uint32_t)s->band[i].y + s->band[i].rows;
        size_t p;

        if (to > (uint32_t)y + rows) {
            to = (uint32_t)y + rows;
        }
        for (p = (from - y) * SB_UI_COLS; from < to && p < (to - y) * SB_UI_COLS; p++) {
            buf[p] = s->band[i].colour;
        }
    }
    for (i = 0; i < s->line_count && i < SB_UI_MAX_LINES; i++) {
        draw_line(&s->line[i], y, rows, buf);
    }
    return true;
}
