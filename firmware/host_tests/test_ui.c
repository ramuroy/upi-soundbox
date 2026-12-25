/* test_ui.c - fonts, text placement, and the screens drawn in strips. */
#include "sb_power.h"
#include "sb_test.h"
#include "sb_ui.h"

#include <stdlib.h>

static sb_ui_screen_t s;
static sb_ui_draw_t d;
static uint16_t whole[SB_UI_COLS * SB_UI_ROWS];
static uint16_t parts[SB_UI_COLS * SB_UI_ROWS];

static const char upi[] = "upi://pay?pa=soundbox.test@invalid&pn=Demo%20Kirana%20Store&am=1250.00"
                          "&cu=INR&tr=SBX00112233AABBCCDD&tn=Sale%20at%20counter%201";

/* Pixels of a colour in rows [from, to). */
static unsigned count(const uint16_t *px, unsigned from, unsigned to, uint16_t colour)
{
    unsigned n = 0;
    unsigned i;

    for (i = from * SB_UI_COLS; i < to * SB_UI_COLS; i++) {
        n += px[i] == colour ? 1u : 0u;
    }
    return n;
}

static bool draw(void)
{
    return sb_ui_begin(&d, &s) &&
           sb_ui_strip(&d, &s, 0, SB_UI_ROWS, whole, sizeof whole / sizeof whole[0]);
}

SB_TEST(fonts)
{
    uint32_t cp;
    int f;

    for (f = 0; f < (int)SB_FONT_COUNT; f++) {
        for (cp = 0; cp < 0x3000u; cp++) {
            bool want = (cp >= 0x20u && cp <= 0x7Eu) || (cp >= 0xA0u && cp <= 0xFFu) ||
                        cp == 0x20B9u;

            SB_REQUIRE((sb_font_glyph((sb_font_t)f, cp) != NULL) == want);
        }
        /* The bits to the right of the cell are never set. */
        if (sb_font_faces[f].width % 8u != 0u) {
            const uint8_t *g = sb_font_glyph((sb_font_t)f, 'W');
            uint8_t past = (uint8_t)(0xFFu >> (sb_font_faces[f].width % 8u));
            unsigned r;

            for (r = 0; r < sb_font_faces[f].height; r++) {
                SB_CHECK_EQ_U(g[(r + 1u) * sb_font_faces[f].row_bytes - 1u] & past, 0);
            }
        }
    }
    SB_CHECK(sb_font_glyph(SB_FONT_COUNT, 'A') == NULL);
}

SB_TEST(utf8)
{
    static const struct {
        const char *in;
        size_t used;
        uint32_t cp;
    } t[] = {
        { "A", 1, 'A' },
        { "\xE2\x82\xB9", 3, 0x20B9 },
        { "\xC3\xA9", 2, 0xE9 },
        { "\xF0\x9F\x98\x80", 4, 0x1F600 },
        { "\xC0\x80", 1, 0xFFFD },         /* overlong */
        { "\xE0\x80\x80", 1, 0xFFFD },
        { "\xED\xA0\x80", 1, 0xFFFD },     /* a surrogate */
        { "\xF4\x90\x80\x80", 1, 0xFFFD }, /* past the end of Unicode */
        { "\xE2\x82", 1, 0xFFFD },         /* cut short */
        { "\x80", 1, 0xFFFD },
        { "\xE2(\xA1", 1, 0xFFFD },
    };
    size_t i;
    uint32_t cp;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        SB_CHECK_EQ_U(sb_font_utf8_next(t[i].in, strlen(t[i].in), &cp), t[i].used);
        SB_CHECK_EQ_U(cp, t[i].cp);
    }
    SB_CHECK_EQ_U(sb_font_utf8_next("", 0, &cp), 0);
    SB_CHECK_EQ_U(sb_font_text_chars("\xE2\x82\xB9" "5"), 2);
    SB_CHECK(sb_font_can_draw("\xE2\x82\xB9" "5"));
    SB_CHECK(!sb_font_can_draw("\xE0\xA4\x95"));
}

SB_TEST(text_lines)
{
    char longest[80];

    sb_ui_clear(&s, SB_UI_WHITE);
    SB_CHECK(sb_ui_text(&s, 0, SB_FONT_16X32, SB_UI_LEFT, SB_UI_BLACK, "123456789012345"));
    SB_CHECK_EQ_U(s.line[0].font, SB_FONT_16X32); /* 15 * 16 = 240 */
    SB_CHECK(sb_ui_text(&s, 0, SB_FONT_16X32, SB_UI_LEFT, SB_UI_BLACK, "1234567890123456"));
    SB_CHECK_EQ_U(s.line[1].font, SB_FONT_12X24);
    memset(longest, 'x', 79);
    longest[79] = '\0';
    SB_CHECK(sb_ui_text(&s, 0, SB_FONT_16X32, SB_UI_LEFT, SB_UI_BLACK, longest));
    SB_CHECK_EQ_U(s.line[2].font, SB_FONT_6X12);
    SB_CHECK_EQ_U(strlen(s.line[2].text), 40);
    SB_CHECK(sb_ui_text(&s, 0, SB_FONT_8X16, SB_UI_LEFT, SB_UI_BLACK, "a\xE0\xA4\x95z\n\xFF!"));
    SB_CHECK_STR(s.line[3].text, "a?z?" "?!");
    while (s.line_count < SB_UI_MAX_LINES) {
        SB_CHECK(sb_ui_text(&s, 0, SB_FONT_8X16, SB_UI_LEFT, SB_UI_BLACK, "x"));
    }
    SB_CHECK(!sb_ui_text(&s, 0, SB_FONT_8X16, SB_UI_LEFT, SB_UI_BLACK, "x"));
    SB_CHECK(!sb_ui_text(&s, 0, SB_FONT_8X16, SB_UI_LEFT, SB_UI_BLACK, NULL));
}

SB_TEST(wrapping)
{
    sb_ui_clear(&s, SB_UI_WHITE);
    SB_CHECK_EQ_U(sb_ui_wrapped(&s, 10, SB_FONT_8X16, SB_UI_BLACK, SB_POWER_WARNING_TEXT, 3), 46);
    SB_CHECK_EQ_U(s.line_count, 2);
    SB_CHECK_STR(s.line[0].text, "Use a 5 V USB-C adapter for");
    SB_CHECK_STR(s.line[1].text, "full volume");
    sb_ui_clear(&s, SB_UI_WHITE);
    (void)sb_ui_wrapped(&s, 0, SB_FONT_16X32, SB_UI_BLACK, "abcdefghijklmnopqrstuvwxyz", 5);
    SB_CHECK_EQ_U(s.line_count, 2); /* a word longer than the line is cut */
    SB_CHECK_STR(s.line[0].text, "abcdefghijklmno");
    SB_CHECK_STR(s.line[1].text, "pqrstuvwxyz");
    sb_ui_clear(&s, SB_UI_WHITE);
    (void)sb_ui_wrapped(&s, 0, SB_FONT_8X16, SB_UI_BLACK, "one two three four five six seven", 1);
    SB_CHECK_EQ_U(s.line_count, 1);
    SB_CHECK_EQ_U(sb_ui_wrapped(&s, 7, SB_FONT_8X16, SB_UI_BLACK, "", 3), 7);
    SB_CHECK_EQ_U(sb_ui_wrapped(&s, 7, SB_FONT_8X16, SB_UI_BLACK, NULL, 3), 7);
}

static sb_sale_view_t showing(void)
{
    sb_sale_view_t v;

    memset(&v, 0, sizeof v);
    v.state = SB_SALE_SHOWING;
    v.online = true;
    v.amount = 125000;
    memcpy(v.amount_text, "1,250.00", 9);
    v.payee = "Demo Kirana Store";
    v.upi = upi;
    v.upi_len = sizeof upi - 1u;
    v.seconds_left = 165;
    return v;
}

static bool has(const char *text)
{
    unsigned i;

    for (i = 0; i < s.line_count; i++) {
        if (strstr(s.line[i].text, text) != NULL) {
            return true;
        }
    }
    return false;
}

SB_TEST(strips_of_any_height_give_one_picture)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { 0 };
    unsigned h;

    sb_ui_sale(&s, &v, &x);
    SB_CHECK(draw());
    for (h = 1; h <= SB_UI_ROWS; h = h < 40u ? h + 1u : h + 37u) {
        unsigned y;

        memset(parts, 0x5A, sizeof parts);
        for (y = 0; y < SB_UI_ROWS; y += h) {
            uint16_t rows = (uint16_t)(SB_UI_ROWS - y < h ? SB_UI_ROWS - y : h);

            SB_REQUIRE(sb_ui_strip(&d, &s, (uint16_t)y, rows, parts + y * SB_UI_COLS,
                                   (size_t)rows * SB_UI_COLS));
        }
        SB_REQUIRE(memcmp(whole, parts, sizeof whole) == 0);
    }
    SB_CHECK(!sb_ui_strip(&d, &s, 0, 0, parts, 1000));
    SB_CHECK(!sb_ui_strip(&d, &s, 319, 2, parts, 1000));
    SB_CHECK(!sb_ui_strip(&d, &s, 0, 2, parts, 479));
    SB_CHECK(!sb_ui_strip(&d, &s, 0, 2, NULL, 480));
}

/* Nothing may be drawn over the code or its quiet zone, whatever is said
 * under it: compare those rows with the bare code. */
SB_TEST(nothing_touches_the_qr)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { "Reconnecting...", SB_POWER_WARNING_TEXT, true, true };
    const sb_qr_layout_t *lay;
    size_t len;

    static char big[SB_QR_MAX_PAYLOAD + 1u];

    memset(big, 'a', sizeof big);
    memcpy(big, upi, sizeof upi - 1u);
    for (len = 20; len <= SB_QR_MAX_PAYLOAD; len += 45u) {
        unsigned k;

        v.upi = big;
        v.upi_len = len;
        for (k = 0; k < 4u; k++) {
            v.online = k != 1u;
            v.cancelling = k == 2u;
            v.notice = k == 3u ? SB_SALE_SAY_LATE_PAYMENT : SB_SALE_SAY_NONE;
            v.notice_amount = 100;
            memcpy(v.notice_amount_text, "1.00", 5);
            sb_ui_sale(&s, &v, &x);
            SB_REQUIRE(draw());
            lay = sb_qr_layout(&d.qr);
            SB_REQUIRE(lay != NULL);
            SB_CHECK_EQ_I(sb_qr_render_strip(&d.qr, 0, lay->text_y, SB_UI_BLACK, SB_UI_WHITE, parts,
                                             sizeof parts / sizeof parts[0]), SB_QR_OK);
            SB_CHECK_MEM(whole, parts, (size_t)lay->text_y * SB_UI_COLS * 2u);
            /* And there is something below it. */
            SB_CHECK(count(whole, lay->text_y, SB_UI_ROWS, SB_UI_WHITE) <
                     (SB_UI_ROWS - lay->text_y) * SB_UI_COLS);
            SB_CHECK(has("1,250.00"));
        }
    }
    v.upi_len = SB_QR_MAX_PAYLOAD + 1u;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK_EQ_U(s.qr_len, 0);
    SB_CHECK(has("QR too long"));
}

SB_TEST(what_each_sale_screen_says)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { 0 };

    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Scan & Pay with any UPI app"));
    SB_CHECK(has("Demo Kirana Store"));
    SB_CHECK(has("2:45 left"));
    v.seconds_left = 5;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("0:05 left"));
    v.online = false;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Reconnecting..."));
    SB_CHECK_EQ_U(s.qr_len, sizeof upi - 1u); /* the QR stays */
    v.state = SB_SALE_CHECKING;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Checking") && !has("Not paid") && s.qr_len == 0u);
    v.state = SB_SALE_PAID;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Paid") && has(SB_FONT_RUPEE_UTF8 "1,250.00"));
    v.late = true;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Late payment"));
    v.state = SB_SALE_CLOSED;
    v.end = SB_SALE_END_EXPIRED;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Not paid: expired"));
    v.state = SB_SALE_ERROR;
    v.error = SB_SALE_ERR_AMOUNT_MISMATCH;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Amount mismatch"));

    memset(&v, 0, sizeof v);
    v.payee = "";
    x.trouble = "No Wi-Fi";
    x.warning = SB_POWER_WARNING_TEXT;
    x.dev_build = true;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Enter amount") && has("No Wi-Fi") && has("adapter") && has("NOT PROTECTED"));
    memcpy(v.entry, "1,25", 5);
    v.hint = SB_SALE_HINT_TOO_LOW;
    v.min = 100;
    v.max = 10000000;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has(SB_FONT_RUPEE_UTF8 "1,25") && has("1.00 to 1,00,000.00"));
    v.notice = SB_SALE_SAY_ALERT_MISMATCH;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Amount mismatch, check"));
}

SB_TEST(what_the_speaker_could_not_say)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { 0 };

    v.state = SB_SALE_PAID;
    v.paid_waits = true;
    v.paid_silent = true;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Paid") && has("No sound") && has("Press any key"));

    v = showing();
    v.notice = SB_SALE_SAY_PAYMENT;
    v.notice_amount = 7700;
    memcpy(v.notice_amount_text, "77.00", 6);
    v.notice_waits = true;
    v.notice_silent = true;
    v.notice_more = 2;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has(SB_FONT_RUPEE_UTF8 "77.00") && has("No sound") && has("Enter") && has("2 more"));
}

/* Finding 2 and S-B1: the screen of the Repeat key cannot be taken for a new
 * payment either. */
SB_TEST(a_repeat_says_last_payment_and_when)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { 0 };

    v.state = SB_SALE_IDLE;
    v.notice = SB_SALE_SAY_LAST;
    v.notice_amount = 15000;
    memcpy(v.notice_amount_text, "150.00", 7);
    memcpy(v.notice_ago, "2 minutes ago", 14);
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Last payment") && has("150.00") && has("2 minutes ago"));
    SB_CHECK(!has("received") && !has("Paid"));
    SB_REQUIRE(draw());
    SB_CHECK_EQ_U(count(whole, 0, SB_UI_ROWS, SB_UI_GREEN), 0);
}

SB_TEST(not_confirmed_is_not_not_paid)
{
    sb_sale_view_t v = showing();
    sb_ui_extra_t x = { 0 };

    v.state = SB_SALE_CLOSED;
    v.end = SB_SALE_END_UNKNOWN;
    sb_ui_sale(&s, &v, &x);
    SB_CHECK(has("Not confirmed") && has("Check before you ask") && has("Press any key"));
    SB_CHECK(!has("Not paid") && !has("not paid"));
}

/* S-m7: with a test gateway every screen of a sale says so. */
SB_TEST(test_is_on_every_screen_of_a_sale)
{
    sb_ui_extra_t x = { "Device not registered", SB_POWER_WARNING_TEXT, true, true };
    unsigned state;
    unsigned notice;

    for (state = 0; state <= (unsigned)SB_SALE_ERROR; state++) {
        for (notice = 0; notice <= (unsigned)SB_SALE_SAY_LAST; notice++) {
            sb_sale_view_t v = showing();

            v.state = (sb_sale_state_t)state;
            v.notice = (sb_sale_say_t)notice;
            memcpy(v.notice_amount_text, "77.00", 6);
            sb_ui_sale(&s, &v, &x);
            SB_CHECK(!has("TEST"));
            v.test = true;
            sb_ui_sale(&s, &v, &x);
            if (!SB_CHECK(has("TEST"))) {
                printf("    state %u, notice %u\n", state, notice);
            }
        }
    }
}

/* Every screen, with everything on it at once: all lines were kept, all are
 * inside the panel, and none lies over another. */
static void check_layout(const char *name)
{
    unsigned i;
    unsigned j;

    SB_CHECK(s.line_count < SB_UI_MAX_LINES && s.band_count <= SB_UI_MAX_BANDS);
    for (i = 0; i < s.line_count; i++) {
        unsigned top = s.line[i].y;
        unsigned end = top + sb_font_faces[s.line[i].font].height;

        SB_CHECK(end <= SB_UI_ROWS);
        for (j = i + 1u; j < s.line_count; j++) {
            unsigned top2 = s.line[j].y;
            unsigned end2 = top2 + sb_font_faces[s.line[j].font].height;

            if (top < end2 && top2 < end && s.line[i].text[0] != '\0' &&
                s.line[j].text[0] != '\0') {
                printf("%s: \"%s\" over \"%s\"\n", name, s.line[i].text, s.line[j].text);
                SB_FAIL("lines overlap");
            }
        }
    }
}

SB_TEST(nothing_overlaps)
{
    sb_ui_extra_t x = { "Device not registered", SB_POWER_WARNING_TEXT, true, true };
    sb_ui_info_t info = { "00112233aabbccdd", "0.1.0", "placeholder-1", "Shop-WiFi -61 dBm",
                          "1.5 A", "soundbox.example.in", "poweron" };
    sb_menu_t m;
    sb_setup_t st;
    uint8_t rnd[SB_SETUP_RANDOM_BYTES] = { 0 };
    unsigned a;
    unsigned b;
    unsigned c;

    for (a = 0; a <= (unsigned)SB_SALE_ERROR; a++) {
        for (b = 0; b <= (unsigned)SB_SALE_SAY_LAST; b++) {
            for (c = 0; c < 44u; c++) {
                sb_sale_view_t v = showing();

                v.state = (sb_sale_state_t)a;
                v.notice = (sb_sale_say_t)b;
                v.notice_amount = 9;
                memcpy(v.notice_amount_text, "99,99,99,999.99", 16);
                memcpy(v.entry, "99,99,99,999.99", 16);
                memcpy(v.amount_text, "99,99,99,999.99", 16);
                v.hint = (sb_sale_hint_t)(c % 6u);
                v.end = (sb_sale_end_t)(c % 4u);
                v.error = (sb_sale_error_t)(c % 11u);
                v.test = (c & 2u) != 0u;
                v.paid_waits = v.notice_waits = (c & 4u) != 0u;
                v.paid_silent = v.notice_silent = (c & 8u) != 0u;
                v.notice_more = (uint8_t)((c & 16u) != 0u ? 63u : 0u);
                memcpy(v.notice_ago, "59 minutes ago", 15);
                v.online = false;
                v.late = (c & 1u) != 0u;
                v.max = SB_PAISE_HARD_MAX;
                sb_ui_sale(&s, &v, &x);
                check_layout("sale");
            }
        }
    }
    sb_menu_init(&m, 100, 0);
    m.update_ready = true;
    for (a = 0; a <= (unsigned)SB_MENU_UPDATE; a++) {
        m.page = (sb_menu_page_t)a;
        sb_ui_menu(&s, &m, &info, "1.2.3");
        check_layout("menu");
        SB_CHECK(draw());
    }
    for (a = 0; a <= (unsigned)SB_SETUP_FAILED; a++) {
        sb_setup_open(&st, "00112233aabbccdd", rnd, true, 0);
        st.step = (sb_setup_step_t)a;
        st.why = SB_SETUP_WHY_SERVER;
        sb_ui_setup(&s, &st, "http://192.168.4.1/");
        check_layout("setup");
        SB_CHECK(draw());
        SB_CHECK_EQ_I(s.qr_len > 0u, a == SB_SETUP_JOIN_AP || a == SB_SETUP_OPEN_PAGE);
    }
    sb_ui_message(&s, SB_UI_RED, "Fault", "The voice pack is damaged");
    check_layout("message");
}

int main(void)
{
    sb_test_begin("ui");
    SB_RUN(fonts);
    SB_RUN(utf8);
    SB_RUN(text_lines);
    SB_RUN(wrapping);
    SB_RUN(strips_of_any_height_give_one_picture);
    SB_RUN(nothing_touches_the_qr);
    SB_RUN(what_each_sale_screen_says);
    SB_RUN(what_the_speaker_could_not_say);
    SB_RUN(a_repeat_says_last_payment_and_when);
    SB_RUN(not_confirmed_is_not_not_paid);
    SB_RUN(test_is_on_every_screen_of_a_sale);
    SB_RUN(nothing_overlaps);
    return sb_test_end();
}
