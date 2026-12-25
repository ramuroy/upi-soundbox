/*
 * fuzz_output.c - what the customer and the shopkeeper hear and see.
 *
 *   voice   an amount to clips. The clips are read back to a number, word by
 *           word, and it must be the same amount.
 *   sound   lists of tones, gaps and clips to samples, in blocks of any size
 *   screen  every screen with any text in it, drawn in strips of any height
 *   qr      any bytes of any length to a QR code on the panel
 *
 * Every output goes into a heap block of exactly the promised size.
 */
#include "fuzz.h"

#include "sb_font.h"
#include "sb_qr.h"
#include "sb_sound.h"
#include "sb_ui.h"
#include "sb_voice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *block(size_t bytes)
{
    void *p = malloc(bytes > 0u ? bytes : 1u);

    FZ_CHECK(p != NULL, "no memory");
    memset(p, 0x5A, bytes > 0u ? bytes : 1u);
    return p;
}

/* ======================================================================= */
/* voice                                                                   */
/* ======================================================================= */

/* One number below a hundred from the list, 0 if there is none. */
static uint32_t read_small(const sb_clip_id_t *id, size_t n, size_t *at, sb_lang_t lang)
{
    uint32_t base = lang == SB_LANG_EN ? SB_CLIP_EN_BASE : SB_CLIP_HI_BASE;
    uint32_t v = 0;

    if (*at < n && id[*at] > base && id[*at] < base + 100u) {
        v = id[(*at)++] - base;
        if (lang == SB_LANG_EN && v >= 20u && v % 10u == 0u && *at < n && id[*at] > base &&
            id[*at] < base + 10u) {
            v += id[(*at)++] - base;
        }
    }
    return v;
}

/* The amount a listener understands. Fails on anything that is no amount. */
static uint64_t listen(const sb_clip_id_t *id, size_t n, sb_lang_t lang)
{
    bool en = lang == SB_LANG_EN;
    const uint32_t unit[4] = { en ? SB_CLIP_EN_CRORE : SB_CLIP_HI_KAROD,
                               en ? SB_CLIP_EN_LAKH : SB_CLIP_HI_LAAKH,
                               en ? SB_CLIP_EN_THOUSAND : SB_CLIP_HI_HAZAAR,
                               en ? SB_CLIP_EN_HUNDRED : SB_CLIP_HI_SAU };
    static const uint32_t worth[4] = { 10000000u, 100000u, 1000u, 100u };
    uint32_t many = en ? SB_CLIP_EN_RUPEES : SB_CLIP_HI_RUPAYE;
    uint32_t one = en ? SB_CLIP_EN_RUPEE : SB_CLIP_HI_RUPAYA;
    uint64_t rupees = 0;
    uint32_t paise = 0;
    uint32_t v;
    size_t at = 0;
    unsigned next = 0;

    for (;;) {
        v = read_small(id, n, &at, lang);
        FZ_CHECK(v > 0u && at < n, "a number is missing");
        while (next < 4u && id[at] != unit[next]) {
            next++;
        }
        if (next == 4u) {
            break;
        }
        FZ_CHECK(next < 3u || v < 10u, "%u hundred", (unsigned)v);
        rupees += (uint64_t)v * worth[next];
        next++;
        at++;
        if (at < n && (id[at] == many || id[at] == one)) {
            v = 0;
            break;
        }
    }
    if (id[at] == many || id[at] == one) {
        rupees += v;
        FZ_CHECK((id[at] == one) == (rupees == 1u), "%llu rupee(s)", (unsigned long long)rupees);
        at++;
        if (at == n) {
            return rupees * 100u;
        }
        if (en) {
            FZ_CHECK(id[at] == SB_CLIP_EN_AND, "no \"and\"");
            at++;
        }
        v = read_small(id, n, &at, lang);
    } else {
        FZ_CHECK(rupees == 0u, "rupees without the word");
    }
    paise = v;
    FZ_CHECK(at + 1u == n && paise > 0u &&
                 id[at] == (en ? (paise == 1u ? SB_CLIP_EN_PAISA : SB_CLIP_EN_PAISE)
                               : (paise == 1u ? SB_CLIP_HI_PAISA : SB_CLIP_HI_PAISE)),
             "the paise are wrong");
    return rupees * 100u + paise;
}

static void one_amount(uint64_t paise, size_t cap, uint8_t pick)
{
    sb_lang_t lang;
    sb_lang_mode_t mode = (sb_lang_mode_t)(pick % 4u);
    sb_voice_kind_t kind = (sb_voice_kind_t)(pick / 4u % 9u);
    sb_clip_id_t *out;
    size_t parts = 0;
    size_t count = 77;
    size_t i;
    sb_voice_status_t st;
    bool speaks = kind == SB_VOICE_PAYMENT_RECEIVED || kind == SB_VOICE_LATE_PAYMENT_RECEIVED;

#ifdef FUZZ_LAST_PAYMENT
    speaks = speaks || kind == SB_VOICE_LAST_PAYMENT;
#endif

    for (lang = SB_LANG_EN; lang < SB_LANG_COUNT; lang = (sb_lang_t)((int)lang + 1)) {
        out = block(SB_VOICE_AMOUNT_MAX_CLIPS * sizeof *out);
        st = sb_voice_amount(lang, paise, out, SB_VOICE_AMOUNT_MAX_CLIPS, &count);
        if (paise == 0u || paise > SB_PAISE_HARD_MAX) {
            FZ_CHECK(st == SB_VOICE_ERR_RANGE && count == 0u, "%llu paise are spoken",
                     (unsigned long long)paise);
        } else {
            FZ_CHECK(st == SB_VOICE_OK && count <= SB_VOICE_AMOUNT_MAX_CLIPS, "status %d", (int)st);
            for (i = 0; i < count; i++) {
                FZ_CHECK(sb_voice_clip_find(out[i]) != NULL &&
                             sb_voice_clip_find(out[i])->lang == (uint8_t)lang,
                         "clip %u", (unsigned)out[i]);
            }
            FZ_CHECK(listen(out, count, lang) == paise, "%llu paise sound like %llu",
                     (unsigned long long)paise, (unsigned long long)listen(out, count, lang));
        }
        free(out);
    }
    out = block(cap * sizeof *out);
    st = sb_voice_announce(kind, mode, paise, out, cap, &count);
    if ((unsigned)mode > (unsigned)SB_LANG_MODE_EN_HI || kind >= SB_VOICE_KIND_COUNT) {
        FZ_CHECK((st == SB_VOICE_ERR_ARG || st == SB_VOICE_ERR_RANGE) && count == 0u, "status %d",
                 (int)st);
    } else if (speaks && paise != SB_VOICE_NO_AMOUNT &&
               (paise == 0u || paise > SB_PAISE_HARD_MAX)) {
        FZ_CHECK(st == SB_VOICE_ERR_RANGE && count == 0u, "status %d", (int)st);
    } else {
        for (lang = SB_LANG_EN; lang < SB_LANG_COUNT; lang = (sb_lang_t)((int)lang + 1)) {
            sb_clip_id_t all[SB_VOICE_ANNOUNCE_MAX_CLIPS];
            size_t n = 0;

            if (mode == SB_LANG_MODE_EN_HI || (int)mode == (int)lang) {
                FZ_CHECK(sb_voice_announce_lang(kind, lang, paise, all,
                                                SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) == SB_VOICE_OK &&
                             n > 0u,
                         "no words");
                FZ_CHECK(st != SB_VOICE_OK ||
                             (parts + n <= count && memcmp(out + parts, all, n * sizeof *all) == 0),
                         "another order");
                parts += n;
            }
        }
        FZ_CHECK(st == (parts <= cap ? SB_VOICE_OK : SB_VOICE_ERR_NO_ROOM) &&
                     count == (parts <= cap ? parts : 0u) && parts <= SB_VOICE_ANNOUNCE_MAX_CLIPS,
                 "%zu clips in room for %zu: status %d", parts, cap, (int)st);
    }
    for (i = 0; st != SB_VOICE_OK && i < cap; i++) {
        FZ_CHECK(out[i] == 0x5A5Au, "an error, but something was written");
    }
    free(out);
}

static void run_voice(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);

    while (!fz_end(&in)) {
        uint8_t how = fz_u8(&in);
        uint64_t paise = (how & 3u) == 0u ? fz_edge(&r) : fz_rnd64(&r) >> (27u + (how >> 2) % 37u);

        fz_say("  %llu paise", (unsigned long long)paise);
        one_amount(paise, fz_below(&in, SB_VOICE_ANNOUNCE_MAX_CLIPS + 2u), fz_u8(&in));
    }
}

static void seed_voice(void)
{
    static const uint8_t some[] = { 1, 2, 0, 33, 0, 1, 33, 1, 2, 33, 2, 40, 33, 6, 80, 33, 2 };

    fz_seed(some, sizeof some);
}

/* ======================================================================= */
/* sound                                                                   */
/* ======================================================================= */

static void run_sound(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);
    uint8_t *clip[SB_SOUND_MAX_PARTS];
    size_t clips = 0;
    static sb_sound_t s;
    uint64_t want = 0;
    uint64_t got = 0;
    size_t i;
    bool more = true;
    int32_t gain = 32768;

    sb_sound_clear(&s);
    while (!fz_end(&in) && want < 200000u) {
        uint8_t op = fz_u8(&in);
        uint16_t a = fz_u16(&in);
        uint16_t hz = (uint16_t)((op & 8u) != 0u ? a : a % 4001u);
        uint16_t ms = (uint16_t)((op & 128u) != 0u ? fz_u16(&in) : fz_u8(&in));
        uint8_t before = s.count;
        bool full = s.count == SB_SOUND_MAX_PARTS;
        bool ok;

        switch (op & 3u) {
        case 0:
            ok = sb_sound_add_tone(&s, hz, ms);
            FZ_CHECK(ok == (!full && hz > 0u && hz <= 4000u && ms > 0u), "tone of %u Hz, %u ms",
                     (unsigned)hz, (unsigned)ms);
            want += ok ? (uint64_t)ms * 16u : 0u;
            break;
        case 1:
            ok = sb_sound_add_gap(&s, ms);
            FZ_CHECK(ok == (!full && ms > 0u), "gap of %u ms", (unsigned)ms);
            want += ok ? (uint64_t)ms * 16u : 0u;
            break;
        case 2:
            if (clips < SB_SOUND_MAX_PARTS) {
                uint32_t bytes = a % 600u;

                clip[clips] = block(bytes);
                for (i = 0; i < bytes; i++) {
                    clip[clips][i] = (op & 16u) != 0u ? 0x80u : (uint8_t)fz_rnd64(&r);
                }
                ok = sb_sound_add_clip(&s, clip[clips], bytes);
                FZ_CHECK(ok == (!full && bytes >= 2u), "clip of %u bytes", (unsigned)bytes);
                want += ok ? bytes / 2u : 0u;
                clips++;
            }
            break;
        default:
            ok = sb_sound_add_signal(&s, (sb_sound_signal_t)(op >> 4));
            FZ_CHECK(!ok || (op >> 4) <= SB_SOUND_NOTICE, "signal %u", op >> 4);
            for (i = before; i < s.count; i++) {
                want += s.part[i].samples;
            }
            break;
        }
        FZ_CHECK(s.count <= SB_SOUND_MAX_PARTS, "too many parts");
    }
    fz_say("  %u parts, %llu samples", (unsigned)s.count, (unsigned long long)want);
    fz_rng_seed(&r, want + 1u);
    while (more) {
        size_t n = 1u + fz_rnd(&r, 2048);
        int16_t *out = block(n * sizeof *out);
        size_t made;

        if (fz_rnd(&r, 4) == 0u) {
            uint8_t volume = (uint8_t)fz_rnd64(&r);
            uint8_t cap = (uint8_t)fz_rnd64(&r);
            uint8_t ceiling = (uint8_t)fz_rnd64(&r);
            unsigned low = volume < cap ? volume : cap;

            gain = sb_sound_gain_q15(volume, cap, ceiling);
            low = low > 100u ? 100u : low;
            FZ_CHECK(gain >= 0 && gain <= 32768 && (uint64_t)gain * 100u <= 32768u * low,
                     "gain %d at %u %%", (int)gain, low);
        }
        made = sb_sound_fill(&s, out, n, gain);
        for (i = 0; i < made; i++) {
            FZ_CHECK(out[i] >= -gain && out[i] <= gain, "sample %d at gain %d", (int)out[i],
                     (int)gain);
        }
        got += made;
        more = made == n;
        FZ_CHECK(more || sb_sound_finished(&s), "it stops before its end");
        FZ_CHECK(got <= want, "it never stops");
        free(out);
    }
    FZ_CHECK(got == want, "%llu samples of %llu", (unsigned long long)got,
             (unsigned long long)want);
    for (i = 0; i < clips; i++) {
        free(clip[i]);
    }
}

static void seed_sound(void)
{
    static const uint8_t some[] = { 1, 2, 3, 0, 0, 9, 1, 0, 0, 60, 2, 0, 100, 9, 2, 1, 0, 9,
                                    0, 3, 0, 90 };

    fz_seed(some, sizeof some);
}

/* ======================================================================= */
/* screen                                                                  */
/* ======================================================================= */

/* A string out of the input, on the heap, with its end: anything a name or a
 * version can be, and worse. */
static char *any_text(fz_in_t *in, size_t most)
{
    static const char *const known[] = {
        "", "Test Shop", "\xE2\x82\xB9 1,250.00", "Caf\xC3\xA9 \xC3\xBC", "a b c d e f g h i j",
        "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
        "\xE0\xA4\xA6\xE0\xA5\x81\xE0\xA4\x95\xE0\xA4\xBE\xE0\xA4\xA8", "\xF0\x9F\x99\x82 ok",
        "     ", "one twothreefourfivesixseveneightnineteneleventwelve thirteen"
    };
    char raw[600];
    uint8_t how = fz_u8(in);
    size_t n;

    if (how < 160u) {
        n = strlen(known[how % 10u]);
        memcpy(raw, known[how % 10u], n);
    } else {
        n = fz_take(in, raw, fz_u8(in) * (how > 250u ? 2u : 1u));
        for (; n > 0u && memchr(raw, '\0', n) != NULL;) {
            *(char *)memchr(raw, '\0', n) = '?';
        }
    }
    n = n > most ? most : n;
    {
        char *s = block(n + 1u);

        memcpy(s, raw, n);
        s[n] = '\0';
        return s;
    }
}

static bool line_with(const sb_ui_screen_t *s, const char *text)
{
    size_t i;

    for (i = 0; i < s->line_count; i++) {
        if (strcmp(s->line[i].text, text) == 0) {
            return true;
        }
    }
    return false;
}

static void check_screen(const sb_ui_screen_t *s)
{
    size_t i;

    FZ_CHECK(s->line_count <= SB_UI_MAX_LINES && s->band_count <= SB_UI_MAX_BANDS &&
                 s->qr_len <= SB_QR_MAX_PAYLOAD,
             "%u lines, %u bands, a QR of %u bytes", (unsigned)s->line_count,
             (unsigned)s->band_count, (unsigned)s->qr_len);
    for (i = 0; i < s->line_count; i++) {
        const sb_ui_line_t *l = &s->line[i];
        size_t n = fz_strnlen(l->text, sizeof l->text);

        FZ_CHECK(n < sizeof l->text && l->font < SB_FONT_COUNT, "line %zu has no end", i);
        FZ_CHECK(sb_font_text_chars(l->text) * sb_font_faces[l->font].width <= SB_UI_COLS,
                 "line %zu is wider than the screen", i);
        FZ_CHECK(sb_font_can_draw(l->text), "line %zu has a character without a picture", i);
    }
}

/* Drawn in strips of any height it is always the same picture. */
static void draw(const sb_ui_screen_t *s, fz_rng_t *r)
{
    static uint16_t whole[SB_UI_COLS * SB_UI_ROWS];
    static sb_ui_draw_t d;
    uint16_t y = 0;
    size_t i;

    FZ_CHECK(sb_ui_begin(&d, s), "the QR of this screen cannot be drawn");
    FZ_CHECK(sb_ui_strip(&d, s, 0, SB_UI_ROWS, whole, SB_UI_COLS * SB_UI_ROWS), "one strip");
    while (y < SB_UI_ROWS) {
        uint16_t rows = (uint16_t)(1u + fz_rnd(r, 60));
        uint16_t *buf;

        rows = rows > SB_UI_ROWS - y ? (uint16_t)(SB_UI_ROWS - y) : rows;
        buf = block(SB_UI_COLS * (size_t)rows * sizeof *buf);
        FZ_CHECK(!sb_ui_strip(&d, s, y, rows, buf, SB_UI_COLS * (size_t)rows - 1u) &&
                     !sb_ui_strip(&d, s, (uint16_t)(SB_UI_ROWS + 1u - rows), rows, buf,
                                  SB_UI_COLS * (size_t)rows),
                 "a strip that does not fit");
        for (i = 0; i < SB_UI_COLS * (size_t)rows; i++) {
            FZ_CHECK(buf[i] == 0x5A5Au, "refused, but drawn");
        }
        FZ_CHECK(sb_ui_strip(&d, s, y, rows, buf, SB_UI_COLS * (size_t)rows), "a strip");
        FZ_CHECK(memcmp(buf, &whole[(size_t)y * SB_UI_COLS],
                        SB_UI_COLS * (size_t)rows * sizeof *buf) == 0,
                 "rows %u to %u look different", (unsigned)y, (unsigned)(y + rows - 1u));
        free(buf);
        y = (uint16_t)(y + rows);
    }
}

static void sale_screen(fz_in_t *in, sb_ui_screen_t *s, char *text[7])
{
    static const uint16_t sizes[] = { 1, 40, 152, 153, 192, 193, 424, 425, 426, 600 };
    sb_sale_view_t v;
    sb_ui_extra_t x;
    fz_rng_t r = fz_fork(in);
    uint8_t f = fz_u8(in);
    char amount[SB_AMOUNT_FORMAT_SIZE + 4u];
    char *upi;

    memset(&v, 0, sizeof v);
    v.state = (sb_sale_state_t)fz_below(in, 9);
    v.online = (f & 1u) != 0u;
    v.cancelling = (f & 2u) != 0u;
    v.late = (f & 4u) != 0u;
    v.amount = fz_edge(&r) % (SB_PAISE_HARD_MAX + 1u);
    v.notice_amount = fz_edge(&r) % (SB_PAISE_HARD_MAX + 1u);
    v.min = fz_edge(&r);
    v.max = fz_edge(&r);
    (void)sb_amount_format(v.amount, v.amount_text, sizeof v.amount_text);
    (void)sb_amount_format(v.notice_amount, v.notice_amount_text, sizeof v.notice_amount_text);
    snprintf(v.entry, sizeof v.entry, "%s", (f & 8u) != 0u ? v.amount_text : "");
    v.hint = (sb_sale_hint_t)fz_below(in, 12);
    v.notice = (sb_sale_say_t)fz_below(in, 8);
    v.end = (sb_sale_end_t)fz_below(in, 8);
    v.error = (sb_sale_error_t)fz_below(in, 16);
    v.seconds_left = (uint32_t)fz_edge(&r);
    v.payee = text[0];
    v.upi_len = sizes[fz_below(in, 10)];
    upi = block(v.upi_len);
    v.upi = upi;
    x.trouble = (f & 16u) != 0u ? text[1] : NULL;
    x.warning = (f & 32u) != 0u ? text[2] : NULL;
    x.dev_build = (f & 64u) != 0u;
    x.update_ready = (f & 128u) != 0u;
    sb_ui_sale(s, &v, &x);
    snprintf(amount, sizeof amount, SB_FONT_RUPEE_UTF8 "%s", v.amount_text);
    if (v.state >= SB_SALE_REQUESTING && v.state <= SB_SALE_CLOSED && v.amount > 0u &&
        (v.state != SB_SALE_SHOWING || v.upi_len <= SB_QR_MAX_PAYLOAD)) {
        FZ_CHECK(line_with(s, amount), "state %d does not show %s", (int)v.state, amount);
    }
    FZ_CHECK(s->qr_len == 0u || (v.state == SB_SALE_SHOWING && s->qr_len == v.upi_len &&
                                 memcmp(s->qr, upi, v.upi_len) == 0),
             "another QR");
    free(upi);
}

static void run_screen(const uint8_t *data, size_t len)
{
    static sb_ui_screen_t s;
    static const uint8_t random[SB_SETUP_RANDOM_BYTES] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    fz_in_t in = { data, len, 0 };
    uint8_t which = fz_u8(&in);
    fz_rng_t r = fz_fork(&in);
    char *text[7];
    size_t i;

    for (i = 0; i < 7u; i++) {
        text[i] = any_text(&in, 500);
    }
    switch (which % 5u) {
    case 0:
    case 1: sale_screen(&in, &s, text); break;
    case 2: {
        sb_ui_info_t info = { text[0], text[1], text[2], text[3], text[4], text[5], text[6] };
        sb_menu_t m;

        sb_menu_init(&m, fz_u8(&in), fz_u8(&in));
        m.page = (sb_menu_page_t)fz_below(&in, 9);
        m.update_ready = fz_chance(&in, 50);
        if (fz_chance(&in, 30)) {
            info.network = NULL;
        }
        sb_ui_menu(&s, &m, fz_chance(&in, 90) ? &info : NULL,
                   fz_chance(&in, 80) ? text[0] : NULL);
        break;
    }
    case 3: {
        sb_setup_t setup;

        sb_setup_open(&setup, "0123456789abcdef", random, fz_chance(&in, 50), 0);
        setup.step = (sb_setup_step_t)fz_below(&in, 8);
        setup.why = (sb_setup_why_t)fz_below(&in, 6);
        sb_ui_setup(&s, &setup, "http://192.168.4.1/");
        break;
    }
    default: {
        uint16_t y = fz_u16(&in);

        sb_ui_message(&s, SB_UI_RED, text[0], text[1]);
        for (i = 0; i < 7u; i++) { /* anywhere, also off the screen */
            (void)sb_ui_text(&s, y, (sb_font_t)fz_below(&in, 5), (sb_ui_align_t)fz_below(&in, 3),
                             SB_UI_BLACK, text[i]);
            (void)sb_ui_band(&s, fz_u16(&in), fz_u16(&in), SB_UI_BLUE);
            y = sb_ui_wrapped(&s, y, (sb_font_t)fz_below(&in, 4), SB_UI_BLACK, text[i],
                              fz_u8(&in) % 20u);
        }
        break;
    }
    }
    check_screen(&s);
    draw(&s, &r);
    for (i = 0; i < 7u; i++) {
        free(text[i]);
    }
}

static void seed_screen(void)
{
    static const uint8_t sale[] = { 0, 1, 2, 1, 4, 5, 3, 6, 1, 1, 3, 4, 41, 2, 1, 3, 1, 1, 4 };
    static const uint8_t menu[] = { 2, 1, 2, 1, 4, 5, 3, 6, 7, 1, 80, 1, 5, 1, 90, 1, 1 };
    static const uint8_t page[] = { 3, 1, 2, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0 };
    static const uint8_t text[] = { 4, 1, 2, 9, 8, 7, 6, 5, 4, 3, 0, 9, 1, 1, 1, 1, 1, 1, 1, 1 };

    fz_seed(sale, sizeof sale);
    fz_seed(menu, sizeof menu);
    fz_seed(page, sizeof page);
    fz_seed(text, sizeof text);
}

/* ======================================================================= */
/* qr                                                                      */
/* ======================================================================= */

static void run_qr(const uint8_t *data, size_t len)
{
    static sb_qr_t qr;
    fz_in_t in = { data, len, 0 };
    fz_rng_t r = fz_fork(&in);
    size_t want = fz_u16(&in) % 600u;
    uint8_t *text = block(want);
    size_t n = fz_take(&in, text, want);
    const sb_qr_layout_t *lay;
    sb_qr_layout_t plan;
    sb_qr_err_t err;
    uint16_t y = 0;
    int x, k;

    for (; n < want; n++) {
        text[n] = (uint8_t)fz_rnd64(&r);
    }
    sb_qr_init(&qr);
    err = sb_qr_encode(&qr, text, want);
    fz_say("  %zu bytes: result %d", want, (int)err);
    FZ_CHECK(err == (want == 0u ? SB_QR_ERR_EMPTY
                                : (want > SB_QR_MAX_PAYLOAD ? SB_QR_ERR_TOO_LONG : SB_QR_OK)),
             "%zu bytes: result %d", want, (int)err);
    FZ_CHECK(sb_qr_plan(want, &plan) == err, "the plan says something else");
    lay = sb_qr_layout(&qr);
    FZ_CHECK((lay != NULL) == (err == SB_QR_OK) && sb_qr_is_encoded(&qr) == (err == SB_QR_OK),
             "a code, or none?");
    if (lay == NULL) {
        uint16_t one[SB_QR_SCREEN_W];

        FZ_CHECK(sb_qr_render_strip(&qr, 0, 1, 1, 0, one, SB_QR_SCREEN_W) ==
                     SB_QR_ERR_NOT_ENCODED,
                 "drawn without a code");
        free(text);
        return;
    }
    FZ_CHECK(memcmp(lay, &plan, sizeof plan) == 0 && lay->version <= SB_QR_MAX_VERSION &&
                 lay->modules == 17u + 4u * lay->version &&
                 lay->square_px == (lay->modules + 8u) * lay->module_px &&
                 lay->square_px <= SB_QR_SCREEN_W && lay->text_y + lay->text_rows == SB_QR_SCREEN_H,
             "the layout does not add up");
    FZ_CHECK(lay->module_px == (want <= SB_QR_MAX_PAYLOAD_LARGE ? 4u : 3u) &&
                 (lay->ecc == SB_QR_ECC_M) == (want <= SB_QR_MAX_PAYLOAD_M),
             "module size or level");
    for (k = 0; k < 7; k++) { /* the three finder patterns are where they belong */
        int m = lay->modules;

        FZ_CHECK(sb_qr_module(&qr, k, 0) && sb_qr_module(&qr, m - 1 - k, 0) &&
                     sb_qr_module(&qr, 0, m - 1 - k) && !sb_qr_module(&qr, k, 7) &&
                     !sb_qr_module(&qr, -1, k) && !sb_qr_module(&qr, m, k),
                 "a finder pattern is wrong");
    }
    while (y < SB_QR_SCREEN_H) {
        uint16_t rows = (uint16_t)(1u + fz_rnd(&r, 64));
        uint16_t *buf;
        uint16_t row;

        rows = rows > SB_QR_SCREEN_H - y ? (uint16_t)(SB_QR_SCREEN_H - y) : rows;
        buf = block(SB_QR_SCREEN_W * (size_t)rows * sizeof *buf);
        FZ_CHECK(sb_qr_render_strip(&qr, y, rows, 1, 0, buf, SB_QR_SCREEN_W * (size_t)rows - 1u) ==
                         SB_QR_ERR_BUFFER &&
                     sb_qr_render_strip(&qr, (uint16_t)(SB_QR_SCREEN_H + 1u - rows), rows, 1, 0,
                                        buf, SB_QR_SCREEN_W * (size_t)rows) == SB_QR_ERR_RANGE,
                 "a strip that does not fit");
        FZ_CHECK(sb_qr_render_strip(&qr, y, rows, 1, 0, buf, SB_QR_SCREEN_W * (size_t)rows) ==
                     SB_QR_OK,
                 "a strip");
        for (row = 0; row < rows; row++) {
            for (x = 0; x < (int)SB_QR_SCREEN_W; x++) {
                int mx = x - lay->qr_x;
                int my = y + row - lay->qr_y;
                bool dark = mx >= 0 && my >= 0 &&
                            sb_qr_module(&qr, mx / lay->module_px, my / lay->module_px);

                FZ_CHECK(buf[(size_t)row * SB_QR_SCREEN_W + (size_t)x] == (dark ? 1u : 0u),
                         "pixel %d,%d", x, y + row);
            }
        }
        free(buf);
        y = (uint16_t)(y + rows);
    }
    free(text);
}

static void seed_qr(void)
{
    static const char upi[] = "\x01\x02\x3Cxupi://pay?pa=shop@bank&pn=Shop&am=125.50&cu=INR&tr=x1";
    static const uint8_t lengths[][4] = { { 1, 2, 152, 0 }, { 1, 2, 153, 0 }, { 1, 2, 192, 0 },
                                          { 1, 2, 193, 0 }, { 1, 2, 169, 1 }, { 1, 2, 170, 1 },
                                          { 1, 2, 0, 0 } };
    size_t i;

    fz_seed(upi, sizeof upi - 1u);
    for (i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        fz_seed(lengths[i], sizeof lengths[i]);
    }
}

/* ---- the table ------------------------------------------------------- */

const fz_target_t fz_output_targets[] = {
    { "voice", "an amount to clips and back", FZ_BYTES, 60, seed_voice, run_voice },
    { "sound", "tones, gaps and clips to samples", FZ_BYTES, 200, seed_sound, run_sound },
    { "screen", "every screen with any text", FZ_BYTES, 900, seed_screen, run_screen },
    { "qr", "any bytes to a QR code on the panel", FZ_BYTES, 640, seed_qr, run_qr },
    { NULL, NULL, FZ_BYTES, 0, NULL, NULL }
};
