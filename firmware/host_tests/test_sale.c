/*
 * test_sale.c - the sale state machine against docs/architecture.md 6.3 and
 * docs/protocol.md 5.3 and 6.
 *
 * The rules are named R1 to R4 as in sb_sale.h. Each has its own tests, and
 * the big matrix checks every state against every event.
 */
#include "sb_sale.h"
#include "sb_test.h"

#include <stdlib.h>

#define REF_A "a1a2a3a4a5a6a7a8" /* what fx_random gives first */
#define REF_X "0123456789abcdef" /* a sale this device does not know */
#define UPI "upi://pay?pa=mock@upisb.invalid&pn=Test%20Shop&am=125.50&cu=INR"
#define AMT 12550u
#define TTL 300u

/* ---- a fake platform ------------------------------------------------ */

#define MAX_SAID 64

typedef struct {
    sb_sale_t sale;
    sb_ms_t now;

    unsigned shows;
    sb_sale_view_t view; /* the last one shown */
    char view_upi[SB_LINK_UPI_SIZE];
    char view_payee[SB_LINK_NAME_SIZE];

    sb_sale_announce_t said[MAX_SAID];
    unsigned said_n;

    unsigned creates;
    char create_ref[SB_LINK_REF_SIZE];
    sb_paise_t create_amount;
    unsigned cancels;
    char cancel_sale[SB_LINK_SALE_ID_SIZE];
    unsigned menus;
    uint64_t handled[MAX_SAID];
    unsigned handled_n;

    bool link_ok;     /* what send_create / send_cancel return */
    bool fail_random;
    uint8_t next_ref; /* makes each reference different and predictable */
} fx_t;

static fx_t F;

/* Copy a string, cut to fit. */
static void put(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);

    if (n >= cap) {
        n = cap - 1u;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool fx_random(void *ctx, uint8_t *out, size_t len)
{
    fx_t *f = (fx_t *)ctx;
    size_t i;

    if (f->fail_random) {
        return false;
    }
    f->next_ref++;
    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)(0xA0u + f->next_ref + i);
    }
    return true;
}

static bool fx_create(void *ctx, const char *ref, sb_paise_t amount)
{
    fx_t *f = (fx_t *)ctx;

    f->creates++;
    put(f->create_ref, sizeof f->create_ref, ref);
    f->create_amount = amount;
    return f->link_ok;
}

static bool fx_cancel(void *ctx, const char *sale)
{
    fx_t *f = (fx_t *)ctx;

    f->cancels++;
    put(f->cancel_sale, sizeof f->cancel_sale, sale);
    return f->link_ok;
}

static void fx_show(void *ctx, const sb_sale_view_t *v)
{
    fx_t *f = (fx_t *)ctx;

    f->shows++;
    f->view = *v;
    memset(f->view_upi, 0, sizeof f->view_upi);
    if (v->upi_len < sizeof f->view_upi) {
        memcpy(f->view_upi, v->upi, v->upi_len);
    }
    put(f->view_payee, sizeof f->view_payee, v->payee);
}

static void fx_announce(void *ctx, const sb_sale_announce_t *a)
{
    fx_t *f = (fx_t *)ctx;

    if (f->said_n < MAX_SAID) {
        f->said[f->said_n] = *a;
    }
    f->said_n++;
}

static void fx_menu(void *ctx)
{
    ((fx_t *)ctx)->menus++;
}

static void fx_handled(void *ctx, uint64_t msg)
{
    fx_t *f = (fx_t *)ctx;

    if (f->handled_n < MAX_SAID) {
        f->handled[f->handled_n] = msg;
    }
    f->handled_n++;
}

static bool fx_init(fx_t *f)
{
    sb_sale_io_t io;

    memset(f, 0, sizeof *f);
    memset(&io, 0, sizeof io);
    f->now = 5000;
    f->link_ok = true;
    io.ctx = f;
    io.random = fx_random;
    io.send_create = fx_create;
    io.send_cancel = fx_cancel;
    io.show = fx_show;
    io.announce = fx_announce;
    io.menu = fx_menu;
    io.handled = fx_handled;
    return sb_sale_init(&f->sale, &io, 0);
}

/* Announcements that claim a payment (first-hand or replayed). */
static unsigned payments_said(const fx_t *f)
{
    unsigned n = 0;
    unsigned i;

    for (i = 0; i < f->said_n && i < MAX_SAID; i++) {
        if (f->said[i].kind == SB_SALE_SAY_PAYMENT || f->said[i].kind == SB_SALE_SAY_LATE_PAYMENT) {
            n++;
        }
    }
    return n;
}

static const sb_sale_announce_t *last_said(const fx_t *f)
{
    return &f->said[(f->said_n - 1u) % MAX_SAID];
}

/* ---- events --------------------------------------------------------- */

static void advance(fx_t *f, uint64_t ms)
{
    sb_ms_t target = f->now + ms;

    while (f->now < target) {
        uint64_t step = target - f->now < 100u ? target - f->now : 100u;
        f->now += step;
        sb_sale_tick(&f->sale, f->now);
    }
}

static sb_key_t key_of(char c)
{
    switch (c) {
    case '.': return SB_KEY_DOT;
    case '<': return SB_KEY_CLEAR;
    case 'E': return SB_KEY_ENTER;
    case 'X': return SB_KEY_CANCEL;
    case 'R': return SB_KEY_REPEAT;
    case 'M': return SB_KEY_MENU;
    default: return (sb_key_t)((int)SB_KEY_0 + (c - '0'));
    }
}

static void keys(fx_t *f, const char *s)
{
    for (; *s != '\0'; s++) {
        sb_sale_on_key(&f->sale, key_of(*s), f->now);
    }
}

static sb_link_msg_t M; /* large: kept out of the stack */

static void fill_sale(sb_link_sale_t *s, const char *ref, const char *sale, sb_paise_t amount,
                      const char *upi, uint32_t ttl)
{
    memset(s, 0, sizeof *s);
    put(s->ref, sizeof s->ref, ref);
    put(s->sale, sizeof s->sale, sale);
    s->amount = amount;
    s->upi_len = strlen(upi);
    memcpy(s->upi, upi, s->upi_len + 1u);
    s->ttl_s = ttl;
}

static void ev_ready_cfg(fx_t *f, const char *ref, const char *sale, sb_paise_t amount,
                         uint32_t ttl, sb_paise_t min, sb_paise_t max, sb_lang_mode_t lang)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_READY;
    M.u.ready.time = 1798156800u;
    snprintf(M.u.ready.cfg.payee, sizeof M.u.ready.cfg.payee, "Test Shop");
    M.u.ready.cfg.min = min;
    M.u.ready.cfg.max = max;
    M.u.ready.cfg.ttl_s = TTL;
    M.u.ready.cfg.lang = lang;
    if (ref != NULL) {
        M.u.ready.has_sale = true;
        fill_sale(&M.u.ready.sale, ref, sale, amount, UPI, ttl);
    }
    sb_sale_on_message(&f->sale, &M, f->now);
}

/* "ready" with no open sale (ref NULL) or with one. */
static void ev_ready(fx_t *f, const char *ref, const char *sale, sb_paise_t amount, uint32_t ttl)
{
    ev_ready_cfg(f, ref, sale, amount, ttl, 100, 10000000, SB_LANG_MODE_EN_HI);
}

static void ev_qr_upi(fx_t *f, const char *ref, const char *sale, sb_paise_t amount,
                      const char *upi, uint32_t ttl)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_SALE_QR;
    fill_sale(&M.u.sale_qr, ref, sale, amount, upi, ttl);
    sb_sale_on_message(&f->sale, &M, f->now);
}

static void ev_qr(fx_t *f, const char *ref, const char *sale, sb_paise_t amount, uint32_t ttl)
{
    ev_qr_upi(f, ref, sale, amount, UPI, ttl);
}

static void ev_rejected(fx_t *f, const char *ref, sb_link_reject_t code)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_SALE_REJECTED;
    put(M.u.sale_rejected.ref, sizeof M.u.sale_rejected.ref, ref);
    M.u.sale_rejected.code = code;
    sb_sale_on_message(&f->sale, &M, f->now);
}

static void ev_closed(fx_t *f, const char *sale, sb_link_closed_t reason)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_SALE_CLOSED;
    put(M.u.sale_closed.sale, sizeof M.u.sale_closed.sale, sale);
    M.u.sale_closed.reason = reason;
    sb_sale_on_message(&f->sale, &M, f->now);
}

static void ev_paid(fx_t *f, const char *ref, const char *sale, sb_paise_t amount, bool late,
                    uint32_t age)
{
    static uint64_t msg = 100;

    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_SALE_PAID;
    M.u.sale_paid.msg = msg++;
    put(M.u.sale_paid.ref, sizeof M.u.sale_paid.ref, ref);
    put(M.u.sale_paid.sale, sizeof M.u.sale_paid.sale, sale);
    M.u.sale_paid.amount = amount;
    M.u.sale_paid.late = late;
    M.u.sale_paid.age_s = age;
    sb_sale_on_message(&f->sale, &M, f->now);
}

static void ev_alert(fx_t *f, sb_link_alert_t code, sb_paise_t amount)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_ALERT;
    M.u.alert.msg = 900;
    M.u.alert.code = code;
    M.u.alert.amount = amount;
    sb_sale_on_message(&f->sale, &M, f->now);
}

/* ---- canonical situations ------------------------------------------- */

/* The reference of the request the device made last. */
static const char *ref_of(const fx_t *f)
{
    return f->create_ref;
}

static void to_idle(fx_t *f)
{
    SB_REQUIRE(fx_init(f));
    ev_ready(f, NULL, NULL, 0, 0);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
}

static void to_requesting(fx_t *f)
{
    to_idle(f);
    keys(f, "125.50E");
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_REQUESTING);
}

static void to_showing(fx_t *f)
{
    to_requesting(f);
    ev_qr(f, ref_of(f), "s_1", AMT, TTL);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_SHOWING);
}

static void to_checking(fx_t *f)
{
    to_showing(f);
    advance(f, (uint64_t)TTL * 1000u);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_CHECKING);
}

static void to_paid(fx_t *f)
{
    to_showing(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 1);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_PAID);
}

static void to_closed(fx_t *f)
{
    to_showing(f);
    ev_closed(f, "s_1", SB_LINK_CLOSED_EXPIRED);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_CLOSED);
}

static void to_error(fx_t *f)
{
    to_requesting(f);
    ev_rejected(f, ref_of(f), SB_LINK_REJECT_BUSY);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_ERROR);
}

static void to_state(fx_t *f, sb_sale_state_t st)
{
    switch (st) {
    case SB_SALE_IDLE: to_idle(f); break;
    case SB_SALE_REQUESTING: to_requesting(f); break;
    case SB_SALE_SHOWING: to_showing(f); break;
    case SB_SALE_CHECKING: to_checking(f); break;
    case SB_SALE_PAID: to_paid(f); break;
    case SB_SALE_CLOSED: to_closed(f); break;
    case SB_SALE_ERROR:
    default: to_error(f); break;
    }
}

/* ---- the table of 6.3, row by row ----------------------------------- */

/* The numbers of architecture 6.3 and protocol 6, written out. */
SB_TEST(constants_are_those_of_the_documents)
{
    SB_CHECK_EQ_U(SB_SALE_REQUEST_TIMEOUT_MS, 10000); /* "no answer in 10 s" */
    SB_CHECK_EQ_U(SB_SALE_PAID_SHOW_MS, 5000);        /* "5 s or any key" */
    SB_CHECK_EQ_U(SB_SALE_CLOSED_SHOW_MS, 3000);      /* "3 s or any key" */
    SB_CHECK_EQ_U(SB_SALE_VOICE_MAX_AGE_S, 600);      /* "up to 600 seconds old" */
    SB_CHECK(SB_SALE_QR_MAX_DEFAULT <= SB_LINK_UPI_BYTES);
    SB_CHECK(SB_SALE_HISTORY >= 8u);
}

SB_TEST(init_and_first_screen)
{
    fx_t *f = &F;
    sb_sale_io_t io;
    sb_sale_t s;
    int i;

    SB_REQUIRE(fx_init(f));
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_U(f->shows, 1); /* the amount screen is drawn at once */
    SB_CHECK_EQ_I(f->view.state, SB_SALE_IDLE);
    SB_CHECK(!f->view.online);
    SB_CHECK_STR(f->view.entry, "");
    SB_CHECK_EQ_U(f->view.min, 100);
    SB_CHECK_EQ_U(f->view.max, 10000000);
    SB_CHECK_EQ_U(f->said_n, 0);

    for (i = 0; i < 5; i++) {
        io = f->sale.io;
        switch (i) {
        case 0: io.random = NULL; break;
        case 1: io.send_create = NULL; break;
        case 2: io.send_cancel = NULL; break;
        case 3: io.show = NULL; break;
        default: io.announce = NULL; break;
        }
        SB_CHECK(!sb_sale_init(&s, &io, 0));
        /* A machine that failed to start ignores everything safely. */
        sb_sale_on_key(&s, SB_KEY_1, 0);
        sb_sale_tick(&s, 100);
        sb_sale_on_link_down(&s, 100);
        memset(&M, 0, sizeof M);
        M.type = SB_LINK_MSG_SALE_PAID;
        sb_sale_on_message(&s, &M, 100);
    }
    io = f->sale.io;
    io.menu = NULL; /* optional */
    SB_CHECK(sb_sale_init(&s, &io, 0));
    sb_sale_on_key(&s, SB_KEY_MENU, 0);
    SB_CHECK(!sb_sale_init(NULL, &io, 0));
    SB_CHECK(!sb_sale_init(&s, NULL, 0));
    SB_CHECK(sb_sale_view(NULL) == NULL);
    SB_CHECK_EQ_U(payments_said(f), 0);
}

SB_TEST(row_idle_enter_with_a_valid_amount)
{
    fx_t *f = &F;

    to_idle(f);
    keys(f, "125.50");
    SB_CHECK_STR(f->view.entry, "125.50");
    SB_CHECK_EQ_U(f->creates, 0);
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_I(f->view.state, SB_SALE_REQUESTING);
    SB_CHECK_STR(sb_sale_state_text(f->view.state), "Getting QR...");
    /* Architecture 3, step 1: a random 64-bit ref and the amount in paise. */
    SB_CHECK_EQ_U(f->creates, 1);
    SB_CHECK(sb_link_is_hex(f->create_ref, 16));
    SB_CHECK_EQ_U(f->create_amount, 12550);
    SB_CHECK_EQ_U(f->view.amount, 12550);
    SB_CHECK_STR(f->view.amount_text, "125.50");
    SB_CHECK_EQ_U(f->said_n, 0);
}

SB_TEST(row_idle_enter_without_a_valid_amount)
{
    fx_t *f = &F;

    to_idle(f);
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_ENTER_AMOUNT);
    keys(f, "0.99E"); /* below Rs 1.00 */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_TOO_LOW);
    keys(f, "<");
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_NONE); /* an edit clears the hint */
    keys(f, "<<<1000000"); /* the seventh digit would pass Rs 1,00,000 */
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_TOO_HIGH);
    SB_CHECK_STR(f->view.entry, "1,00,000");
    keys(f, ".000");
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_TWO_DECIMALS);
    SB_CHECK_EQ_U(f->creates, 0);
    keys(f, "E"); /* exactly the maximum is fine */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->create_amount, 10000000);
}

SB_TEST(row_requesting_sale_qr)
{
    fx_t *f = &F;

    to_requesting(f);
    ev_qr(f, ref_of(f), "s_1", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_I(f->view.state, SB_SALE_SHOWING);
    /* Byte for byte, with the amount, the shop name and the countdown. */
    SB_CHECK_EQ_U(f->view.upi_len, strlen(UPI));
    SB_CHECK_STR(f->view_upi, UPI);
    SB_CHECK_EQ_U(f->view.amount, AMT);
    SB_CHECK_STR(f->view.amount_text, "125.50");
    SB_CHECK_STR(f->view_payee, "Test Shop");
    SB_CHECK_EQ_U(f->view.seconds_left, TTL);
    SB_CHECK(f->view.online);
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_U(f->cancels, 0);
}

SB_TEST(row_requesting_sale_rejected)
{
    static const struct { sb_link_reject_t code; sb_sale_error_t err; } c[] = {
        { SB_LINK_REJECT_AMOUNT, SB_SALE_ERR_REJECT_AMOUNT },
        { SB_LINK_REJECT_BUSY, SB_SALE_ERR_REJECT_BUSY },
        { SB_LINK_REJECT_GATEWAY, SB_SALE_ERR_REJECT_GATEWAY },
        { SB_LINK_REJECT_DISABLED, SB_SALE_ERR_REJECT_DISABLED },
        { SB_LINK_REJECT_RATE, SB_SALE_ERR_REJECT_RATE },
    };
    fx_t *f = &F;
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        to_requesting(f);
        ev_rejected(f, ref_of(f), c[i].code);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
        SB_CHECK_EQ_I(f->view.error, c[i].err);
        SB_CHECK(strlen(sb_sale_error_text(f->view.error)) > 0); /* "the reason, in words" */
        SB_CHECK_EQ_U(f->said_n, 0);
    }
    /* A rejection of some other request is not ours. */
    to_requesting(f);
    ev_rejected(f, "0000000000000000", SB_LINK_REJECT_BUSY);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
}

SB_TEST(row_requesting_no_answer_in_10_s)
{
    fx_t *f = &F;

    to_requesting(f);
    advance(f, SB_SALE_REQUEST_TIMEOUT_MS - 100u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    advance(f, 100);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_UNREACHABLE);
    SB_CHECK_STR(sb_sale_error_text(f->view.error), "Server not reachable");
    SB_CHECK_EQ_U(f->said_n, 0);
}

SB_TEST(row_showing_sale_paid)
{
    fx_t *f = &F;

    to_showing(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 1);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_I(f->view.state, SB_SALE_PAID);
    SB_CHECK_STR(f->view.amount_text, "125.50");
    SB_CHECK(!f->view.late);
    SB_CHECK_EQ_U(f->view.upi_len, 0); /* the QR is gone */
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_PAYMENT);
    SB_CHECK_EQ_U(f->said[0].amount, AMT);
    SB_CHECK(f->said[0].voice);
    SB_CHECK(f->said[0].speak_amount);
    SB_CHECK(!f->said[0].repeat);
    SB_CHECK_EQ_I(f->said[0].lang, SB_LANG_MODE_EN_HI);
}

SB_TEST(row_showing_sale_closed)
{
    static const struct { sb_link_closed_t reason; sb_sale_end_t end; const char *text; } c[] = {
        { SB_LINK_CLOSED_EXPIRED, SB_SALE_END_EXPIRED, "Not paid: expired" },
        { SB_LINK_CLOSED_CANCELLED, SB_SALE_END_CANCELLED, "Cancelled" },
        { SB_LINK_CLOSED_FAILED, SB_SALE_END_FAILED, "Not paid: failed" },
    };
    fx_t *f = &F;
    size_t i;

    for (i = 0; i < 3; i++) {
        to_showing(f);
        ev_closed(f, "s_1", c[i].reason);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
        SB_CHECK_EQ_I(f->view.end, c[i].end);
        SB_CHECK_STR(sb_sale_end_text(f->view.end), c[i].text);
        SB_CHECK_EQ_U(f->said_n, 0);
    }
    /* sale.closed for another sale changes nothing. */
    to_showing(f);
    ev_closed(f, "s_2", SB_LINK_CLOSED_EXPIRED);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
}

SB_TEST(row_showing_cancel_key_waits_for_the_server)
{
    fx_t *f = &F;

    to_showing(f);
    keys(f, "X");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING); /* stays */
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_STR(f->cancel_sale, "s_1");
    SB_CHECK(f->view.cancelling);
    SB_CHECK_STR(f->view_upi, UPI); /* the QR is still there: it may still be paid */
    keys(f, "XXX");
    SB_CHECK_EQ_U(f->cancels, 1); /* asked once */
    ev_qr(f, ref_of(f), "s_1", AMT, TTL); /* the QR message comes a second time */
    SB_CHECK_EQ_U(f->cancels, 1);         /* still once on this connection */
    SB_CHECK(f->view.cancelling);
    advance(f, 60000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING); /* however long */
    ev_closed(f, "s_1", SB_LINK_CLOSED_CANCELLED);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_STR(sb_sale_end_text(f->view.end), "Cancelled");

    /* The payment can win the race against the cancel. */
    to_showing(f);
    keys(f, "X");
    ev_paid(f, ref_of(f), "s_1", AMT, false, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);
}

SB_TEST(row_showing_countdown_reaches_zero)
{
    fx_t *f = &F;
    unsigned shows;
    uint32_t s;

    /* The count rounds up: "300" stays until a whole second has passed,
     * and "1" stays until the very end. */
    to_showing(f);
    shows = f->shows;
    advance(f, 900);
    SB_CHECK_EQ_U(f->view.seconds_left, TTL);
    SB_CHECK_EQ_U(f->shows, shows); /* and nothing was redrawn */
    advance(f, 100);
    SB_CHECK_EQ_U(f->view.seconds_left, TTL - 1u);

    to_showing(f);
    /* One redraw per second, each showing one second less. */
    for (s = TTL; s > 1u; s--) {
        SB_CHECK_EQ_U(f->view.seconds_left, s);
        shows = f->shows;
        advance(f, 1000);
        SB_CHECK_EQ_U(f->shows, shows + 1u);
    }
    SB_CHECK_EQ_U(f->view.seconds_left, 1);
    advance(f, 900);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    advance(f, 100);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    SB_CHECK_STR(sb_sale_state_text(f->view.state), "Checking payment...");
    SB_CHECK_EQ_U(f->view.upi_len, 0);
    SB_CHECK_EQ_U(f->said_n, 0);
}

SB_TEST(row_checking)
{
    fx_t *f = &F;

    /* sale.paid -> PAID */
    to_checking(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 2);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);

    /* sale.closed -> CLOSED */
    to_checking(f);
    ev_closed(f, "s_1", SB_LINK_CLOSED_EXPIRED);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_I(f->view.end, SB_SALE_END_EXPIRED);

    /* After a reconnect, "ready" with no open sale and no pending sale.paid -> CLOSED */
    to_checking(f);
    sb_sale_on_link_down(&f->sale, f->now);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_I(f->view.end, SB_SALE_END_UNKNOWN);
    SB_CHECK_EQ_U(f->said_n, 0);

    /* The pending sale.paid comes before "ready": PAID, and "ready" leaves it. */
    to_checking(f);
    sb_sale_on_link_down(&f->sale, f->now);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 30);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);

    /* The server says the sale is still open with time left: the QR returns. */
    to_checking(f);
    sb_sale_on_link_down(&f->sale, f->now);
    ev_ready(f, ref_of(f), "s_1", AMT, 45);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_U(f->view.seconds_left, 45);
    SB_CHECK_STR(f->view_upi, UPI);
    /* ... and with no time left it stays "Checking payment...". */
    to_checking(f);
    ev_ready(f, ref_of(f), "s_1", AMT, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
}

SB_TEST(row_paid_5_s_or_any_key)
{
    static const char any[] = "0123456789.<EXM";
    fx_t *f = &F;
    size_t i;

    to_paid(f);
    advance(f, SB_SALE_PAID_SHOW_MS - 100u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    advance(f, 100);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, ""); /* ready for the next sale */

    for (i = 0; i < sizeof any - 1; i++) {
        char k[2] = { any[i], '\0' };
        to_paid(f);
        keys(f, k);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
        /* Finding 5: a digit or the dot is the first key of the next amount.
         * Any other key only leaves the screen. */
        SB_CHECK_STR(f->view.entry, any[i] == '.' ? "0." : i < 10u ? k : "");
        SB_CHECK_EQ_U(f->menus, 0);
        SB_CHECK_EQ_U(f->creates, 1);
    }

    /* Paid before the QR ever arrived (it was lost): the amount line is
     * empty afterwards all the same. */
    to_requesting(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 0);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_PAID);
    advance(f, SB_SALE_PAID_SHOW_MS);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "");
}

SB_TEST(row_closed_3_s_or_any_key)
{
    static const char any[] = "0123456789.<EXM";
    fx_t *f = &F;
    size_t i;

    to_closed(f);
    advance(f, SB_SALE_CLOSED_SHOW_MS - 100u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    advance(f, 100);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "");
    for (i = 0; i < sizeof any - 1; i++) {
        char k[2] = { any[i], '\0' };
        to_closed(f);
        keys(f, k);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
        SB_CHECK_STR(f->view.entry, any[i] == '.' ? "0." : i < 10u ? k : "");
    }
}

SB_TEST(row_error_30_s_or_any_key)
{
    static const char any[] = "0123456789.<EXM";
    fx_t *f = &F;
    size_t i;

    to_error(f);
    advance(f, SB_SALE_ERROR_SHOW_MS - 100u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    advance(f, 100);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "125.50");
    for (i = 0; i < sizeof any - 1; i++) {
        char k[2] = { any[i], '\0' };
        to_error(f);
        keys(f, k);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
        /* The amount that failed is still on the line, to try again, unless
         * the key began another one. */
        SB_CHECK_STR(f->view.entry, any[i] == '.' ? "0." : i < 10u ? k : "125.50");
    }
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->create_amount, AMT);
}

/* ---- every state against every event -------------------------------- */

typedef enum {
    E_DIGIT, E_DOT, E_CLEAR, E_ENTER, E_CANCEL, E_REPEAT, E_MENU,
    E_TICK_1S, E_TICK_10S, E_TICK_400S, E_LINK_DOWN,
    E_READY_NONE, E_READY_OURS, E_QR_OURS, E_QR_OTHER,
    E_REJECTED_OURS, E_REJECTED_OTHER, E_CLOSED_OURS, E_CLOSED_OTHER,
    E_PAID_OURS, E_PAID_OURS_WRONG_AMOUNT, E_PAID_OTHER, E_PAID_OTHER_LATE,
    E_ALERT_MISMATCH, E_ALERT_ORPHAN, E_OTA,
    E_COUNT
} ev_t;

#define I SB_SALE_IDLE
#define Q SB_SALE_REQUESTING
#define S SB_SALE_SHOWING
#define C SB_SALE_CHECKING
#define P SB_SALE_PAID
#define D SB_SALE_CLOSED
#define X SB_SALE_ERROR

/* next[event][state], states in the order IDLE, REQUESTING, SHOWING,
 * CHECKING, PAID, CLOSED, ERROR. */
static const sb_sale_state_t NEXT[E_COUNT][7] = {
    /*                          I  Q  S  C  P  D  X */
    [E_DIGIT]                 = { I, Q, S, C, I, I, I },
    [E_DOT]                   = { I, Q, S, C, I, I, I },
    [E_CLEAR]                 = { I, Q, S, C, I, I, I },
    [E_ENTER]                 = { I, Q, S, C, I, I, I }, /* IDLE: the line is empty */
    [E_CANCEL]                = { I, Q, S, C, I, I, I },
    [E_REPEAT]                = { I, Q, S, C, P, D, X }, /* never "any key" */
    [E_MENU]                  = { I, Q, S, C, I, I, I },
    [E_TICK_1S]               = { I, Q, S, C, P, D, X },
    [E_TICK_10S]              = { I, X, S, C, I, I, X },
    [E_TICK_400S]             = { I, I, C, C, I, I, I }, /* ERROR for 30 s */
    [E_LINK_DOWN]             = { I, Q, S, C, P, D, X }, /* never leaves a state */
    [E_READY_NONE]            = { I, Q, D, D, P, D, X },
    [E_READY_OURS]            = { S, S, S, S, P, D, X }, /* IDLE: a restart during a sale */
    [E_QR_OURS]               = { I, S, S, S, P, D, X },
    [E_QR_OTHER]              = { I, Q, S, C, P, D, X },
    [E_REJECTED_OURS]         = { I, X, S, C, P, D, X },
    [E_REJECTED_OTHER]        = { I, Q, S, C, P, D, X },
    [E_CLOSED_OURS]           = { I, Q, D, D, P, D, X },
    [E_CLOSED_OTHER]          = { I, Q, S, C, P, D, X },
    [E_PAID_OURS]             = { I, P, P, P, P, P, X },
    [E_PAID_OURS_WRONG_AMOUNT]= { I, X, X, X, P, X, X },
    [E_PAID_OTHER]            = { I, Q, S, C, P, D, X },
    [E_PAID_OTHER_LATE]       = { I, Q, S, C, P, D, X },
    [E_ALERT_MISMATCH]        = { I, Q, S, C, P, D, X },
    [E_ALERT_ORPHAN]          = { I, Q, S, C, P, D, X },
    [E_OTA]                   = { I, Q, S, C, P, D, X },
};

#undef I
#undef Q
#undef S
#undef C
#undef P
#undef D
#undef X

/* The reference the canonical situation uses, also when no request was made. */
static const char *matrix_ref(const fx_t *f)
{
    return f->creates > 0 ? f->create_ref : REF_A;
}

static void fire(fx_t *f, ev_t e)
{
    switch (e) {
    case E_DIGIT: keys(f, "5"); break;
    case E_DOT: keys(f, "."); break;
    case E_CLEAR: keys(f, "<"); break;
    case E_ENTER: keys(f, "E"); break;
    case E_CANCEL: keys(f, "X"); break;
    case E_REPEAT: keys(f, "R"); break;
    case E_MENU: keys(f, "M"); break;
    case E_TICK_1S: advance(f, 1000); break;
    case E_TICK_10S: advance(f, 10000); break;
    case E_TICK_400S: advance(f, 400000); break;
    case E_LINK_DOWN: sb_sale_on_link_down(&f->sale, f->now); break;
    case E_READY_NONE: ev_ready(f, NULL, NULL, 0, 0); break;
    case E_READY_OURS: ev_ready(f, matrix_ref(f), "s_1", AMT, 100); break;
    case E_QR_OURS: ev_qr(f, matrix_ref(f), "s_1", AMT, 100); break;
    case E_QR_OTHER: ev_qr(f, "ffffffffffffffff", "s_9", AMT, 100); break;
    case E_REJECTED_OURS: ev_rejected(f, matrix_ref(f), SB_LINK_REJECT_GATEWAY); break;
    case E_REJECTED_OTHER: ev_rejected(f, "ffffffffffffffff", SB_LINK_REJECT_GATEWAY); break;
    case E_CLOSED_OURS: ev_closed(f, "s_1", SB_LINK_CLOSED_FAILED); break;
    case E_CLOSED_OTHER: ev_closed(f, "s_9", SB_LINK_CLOSED_FAILED); break;
    case E_PAID_OURS: ev_paid(f, matrix_ref(f), "s_1", AMT, false, 1); break;
    case E_PAID_OURS_WRONG_AMOUNT: ev_paid(f, matrix_ref(f), "s_1", AMT + 1u, false, 1); break;
    case E_PAID_OTHER: ev_paid(f, "ffffffffffffffff", "s_9", 7700, false, 1); break;
    case E_PAID_OTHER_LATE: ev_paid(f, "ffffffffffffffff", "s_9", 7700, true, 1); break;
    case E_ALERT_MISMATCH: ev_alert(f, SB_LINK_ALERT_MISMATCH, 5000); break;
    case E_ALERT_ORPHAN: ev_alert(f, SB_LINK_ALERT_ORPHAN, 5000); break;
    case E_OTA:
    default:
        memset(&M, 0, sizeof M);
        M.type = SB_LINK_MSG_OTA_OFFER;
        sb_sale_on_message(&f->sale, &M, f->now);
        break;
    }
}

static bool is_paid_event(ev_t e)
{
    return e == E_PAID_OURS || e == E_PAID_OURS_WRONG_AMOUNT || e == E_PAID_OTHER ||
           e == E_PAID_OTHER_LATE;
}

SB_TEST(matrix_every_state_every_event)
{
    fx_t *f = &F;
    int st;
    int e;
    unsigned cells = 0;

    for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
        for (e = 0; e < E_COUNT; e++) {
            unsigned said_before;
            unsigned paid_before;
            sb_sale_state_t got;

            to_state(f, (sb_sale_state_t)st);
            if (sb_sale_state(&f->sale) != (sb_sale_state_t)st) {
                SB_FAIL("could not reach the starting state");
                return;
            }
            said_before = f->said_n;
            paid_before = payments_said(f);
            fire(f, (ev_t)e);
            got = sb_sale_state(&f->sale);
            if (!SB_CHECK_EQ_I(got, NEXT[e][st])) {
                printf("    state %d, event %d\n", st, e);
            }
            cells++;

            /* R2: only a sale.paid event may add a payment announcement or
             * lead into PAID. (Repeat replays one that was already made.) */
            if (!is_paid_event((ev_t)e) && e != E_REPEAT) {
                if (payments_said(f) != paid_before ||
                    (got == SB_SALE_PAID && st != SB_SALE_PAID)) {
                    SB_FAIL("a payment was announced or shown without sale.paid");
                    printf("    state %d, event %d\n", st, e);
                }
            }
            /* R4: CLOSED only from the server's word. */
            if (got == SB_SALE_CLOSED && st != SB_SALE_CLOSED) {
                SB_CHECK(e == E_CLOSED_OURS || e == E_READY_NONE);
            }
            /* R1: the wrong amount is never announced for a sale the device remembers. */
            if (e == E_PAID_OURS_WRONG_AMOUNT && st != SB_SALE_IDLE) {
                SB_CHECK_EQ_U(f->said_n, said_before);
            }
            /* The view that was shown is the state the machine is in. */
            SB_CHECK_EQ_I(f->view.state, got);
            /* Keys and ticks never announce anything new. */
            if (e <= E_LINK_DOWN && e != E_REPEAT) {
                SB_CHECK_EQ_U(f->said_n, said_before);
            }
        }
    }
    SB_CHECK_EQ_U(cells, 7u * (unsigned)E_COUNT);
}

/* ---- R1: the amount must match -------------------------------------- */

SB_TEST(r1_sale_qr_with_another_amount)
{
    static const sb_paise_t wrong[] = { AMT - 1u, AMT + 1u, 1255, 125500, 1, 10000000 };
    fx_t *f = &F;
    size_t i;

    for (i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        to_requesting(f);
        ev_qr(f, ref_of(f), "s_1", wrong[i], TTL);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
        SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_AMOUNT_MISMATCH);
        SB_CHECK_STR(sb_sale_error_text(f->view.error), "Amount mismatch");
        SB_CHECK_EQ_U(f->view.upi_len, 0); /* no QR was ever on the screen */
        SB_CHECK_EQ_U(f->said_n, 0);       /* "announces nothing" */
        /* The wrong sale is not left payable. */
        SB_CHECK_EQ_U(f->cancels, 1);
        SB_CHECK_STR(f->cancel_sale, "s_1");
        /* A payment for it afterwards is still not announced. */
        ev_paid(f, ref_of(f), "s_1", wrong[i], false, 1);
        SB_CHECK_EQ_U(f->said_n, 0);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    }
    /* The same through "ready" after a reconnect. */
    to_requesting(f);
    sb_sale_on_link_down(&f->sale, f->now);
    ev_ready(f, ref_of(f), "s_1", AMT + 100u, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_AMOUNT_MISMATCH);
    SB_CHECK_EQ_U(f->said_n, 0);
    /* And when "ready" brings a different amount for a QR already showing. */
    to_showing(f);
    ev_ready(f, ref_of(f), "s_1", AMT + 100u, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_AMOUNT_MISMATCH);
    SB_CHECK_EQ_U(f->view.upi_len, 0);
}

SB_TEST(r1_sale_paid_with_another_amount)
{
    static const sb_sale_state_t from[] = { SB_SALE_REQUESTING, SB_SALE_SHOWING,
                                            SB_SALE_CHECKING, SB_SALE_CLOSED };
    static const sb_paise_t wrong[] = { AMT - 1u, AMT + 1u, 1, 125500 };
    fx_t *f = &F;
    size_t i, k;

    for (i = 0; i < sizeof from / sizeof from[0]; i++) {
        for (k = 0; k < sizeof wrong / sizeof wrong[0]; k++) {
            to_state(f, from[i]);
            ev_paid(f, ref_of(f), "s_1", wrong[k], (k % 2u) != 0u, 1);
            SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
            SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_AMOUNT_MISMATCH);
            SB_CHECK_EQ_U(f->said_n, 0); /* nothing is announced, not even a tone */
            /* Repeat has nothing to say either. */
            keys(f, "R");
            SB_CHECK_EQ_U(f->said_n, 0);
        }
    }
}

SB_TEST(r1_applies_to_remembered_past_sales)
{
    fx_t *f = &F;
    char old_ref[SB_LINK_REF_SIZE];

    /* Sale 1 expires. Sale 2 is showing. A payment for sale 1 arrives with
     * another amount: a notice, no announcement, and the QR stays. */
    to_closed(f);
    put(old_ref, sizeof old_ref, ref_of(f));
    keys(f, "200E");
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_REQUESTING);
    ev_qr(f, ref_of(f), "s_2", 20000, TTL);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_SHOWING);
    ev_paid(f, old_ref, "s_1", AMT + 50u, true, 5);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_MISMATCH);
    SB_CHECK_STR(f->view_upi, UPI);
    /* With the right amount it is announced as a late payment. */
    ev_paid(f, old_ref, "s_1", AMT, true, 5);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_LATE_PAYMENT);
    SB_CHECK_EQ_U(f->said[0].amount, AMT);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
}

/* Showing the same sale again does not use up the memory of other sales. */
SB_TEST(r1_memory_is_not_used_up_by_one_sale)
{
    fx_t *f = &F;
    char ref_b[SB_LINK_REF_SIZE];
    char ref_a[SB_LINK_REF_SIZE];
    int i;

    /* Sale B (125.50) expires. */
    to_closed(f);
    put(ref_b, sizeof ref_b, ref_of(f));
    keys(f, "1");
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
    keys(f, "<<<<<<<<80E");
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_REQUESTING);
    put(ref_a, sizeof ref_a, ref_of(f));
    ev_qr(f, ref_a, "s_a", 8000, TTL);
    /* Sale A is listed again by "ready" many times (a flaky link). */
    for (i = 0; i < 40; i++) {
        ev_closed(f, "s_a", SB_LINK_CLOSED_FAILED);
        keys(f, "1");
        keys(f, "X");
        SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
        sb_sale_on_link_down(&f->sale, f->now);
        ev_ready(f, ref_a, "s_a", 8000, 100);
        SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_SHOWING);
    }
    /* R1 still holds for sale B. */
    f->said_n = 0;
    ev_paid(f, ref_b, "s_1", AMT + 1u, true, 0);
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_MISMATCH);
    ev_paid(f, ref_b, "s_1", AMT, true, 0);
    SB_CHECK_EQ_U(f->said_n, 1);
}

SB_TEST(r1_our_ref_but_another_sale_id)
{
    fx_t *f = &F;

    to_showing(f);
    ev_paid(f, ref_of(f), "s_other", AMT, false, 1);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_BAD_REPLY);
    SB_CHECK_EQ_U(f->said_n, 0);

    to_showing(f);
    ev_qr(f, ref_of(f), "s_other", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    to_showing(f);
    ev_ready(f, ref_of(f), "s_other", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_U(f->said_n, 0);
}

/* ---- R2: a payment is announced only from sale.paid ------------------ */

/* Hammer the machine with everything except sale.paid. */
SB_TEST(r2_nothing_but_sale_paid_announces_a_payment)
{
    fx_t *f = &F;
    unsigned long i;
    unsigned long by_state[7] = { 0 };
    int st;

    srand(20261225u);
    SB_REQUIRE(fx_init(f));
    for (i = 0; i < 400000ul; i++) {
        int r = rand() % 100;

        if (r < 45) {
            static const char k[] = "0123456789.<EEEXRM";
            char one[2] = { k[(size_t)rand() % (sizeof k - 1)], '\0' };
            keys(f, one);
        } else if (r < 65) {
            advance(f, (uint64_t)(rand() % 3000));
        } else if (r < 68) {
            advance(f, (uint64_t)(rand() % 400000));
        } else if (r < 72) {
            sb_sale_on_link_down(&f->sale, f->now);
        } else if (r < 78) {
            ev_ready(f, NULL, NULL, 0, 0);
        } else if (r < 82) {
            ev_ready(f, f->creates > 0 && rand() % 2 ? f->create_ref : REF_A, "s_1",
                     rand() % 3 ? f->sale.amount : AMT, (uint32_t)(rand() % 400));
        } else if (r < 90) {
            ev_qr(f, f->creates > 0 && rand() % 4 ? f->create_ref : REF_A, rand() % 4 ? "s_1" : "s_2",
                  rand() % 4 ? f->sale.amount : AMT + 1u, (uint32_t)(rand() % 400));
        } else if (r < 93) {
            ev_rejected(f, f->create_ref, (sb_link_reject_t)(rand() % 5));
        } else if (r < 97) {
            ev_closed(f, rand() % 4 ? "s_1" : "s_2", (sb_link_closed_t)(rand() % 3));
        } else if (r < 99) {
            ev_alert(f, (sb_link_alert_t)(rand() % 2), (sb_paise_t)(rand() % 100000));
        } else {
            fire(f, E_OTA);
        }
        st = (int)sb_sale_state(&f->sale);
        if (st < 0 || st > (int)SB_SALE_ERROR) {
            SB_FAIL("state out of range");
            return;
        }
        by_state[st]++;
        if (st == (int)SB_SALE_PAID || payments_said(f) != 0) {
            SB_FAIL("PAID or a payment announcement without any sale.paid");
            printf("    after %lu events\n", i);
            return;
        }
        if (f->said_n >= MAX_SAID) {
            f->said_n = 0; /* only alerts can be in there; make room */
        }
    }
    /* The storm really went through the other states. */
    SB_CHECK(by_state[SB_SALE_IDLE] > 1000);
    SB_CHECK(by_state[SB_SALE_REQUESTING] > 1000);
    SB_CHECK(by_state[SB_SALE_SHOWING] > 1000);
    SB_CHECK(by_state[SB_SALE_CHECKING] > 1000);
    SB_CHECK(by_state[SB_SALE_CLOSED] > 1000);
    SB_CHECK(by_state[SB_SALE_ERROR] > 1000);
    SB_CHECK_EQ_U(by_state[SB_SALE_PAID], 0);
}

SB_TEST(r2_alerts_are_never_a_success_announcement)
{
    fx_t *f = &F;
    int st;

    for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
        to_state(f, (sb_sale_state_t)st);
        f->said_n = 0;
        ev_alert(f, SB_LINK_ALERT_MISMATCH, 9900);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), st);
        SB_REQUIRE(f->said_n == 1);
        SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_ALERT_MISMATCH);
        SB_CHECK(!f->said[0].speak_amount); /* no amount is ever spoken for an alert */
        SB_CHECK_EQ_U(payments_said(f), 0);
        SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_ALERT_MISMATCH);
        SB_CHECK_EQ_U(f->view.notice_amount, 9900);
        SB_CHECK_STR(sb_sale_notice_text(f->view.notice), "Amount mismatch, check with customer");
        ev_alert(f, SB_LINK_ALERT_ORPHAN, 100);
        SB_CHECK_EQ_I(last_said(f)->kind, SB_SALE_SAY_ALERT_ORPHAN);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), st);
        SB_CHECK_EQ_U(payments_said(f), 0);
        /* Repeat replays the alert, not a payment, and only when no sale is open. */
        keys(f, "R");
        SB_CHECK_EQ_I(last_said(f)->kind, SB_SALE_SAY_ALERT_ORPHAN);
        SB_CHECK_EQ_I(last_said(f)->repeat, st == SB_SALE_IDLE || st == SB_SALE_PAID ||
                                                st == SB_SALE_CLOSED);
    }
}

/* ---- R3 and R4: expiry and "not paid" belong to the server ----------- */

/* The case named in the task: the link drops while the QR is showing, then
 * the countdown reaches zero. */
SB_TEST(r3_r4_link_drops_while_showing_then_countdown_hits_zero)
{
    fx_t *f = &F;
    static const char all_keys[] = "0123456789.<EXRM";
    size_t i;

    to_showing(f);
    advance(f, 100000);
    sb_sale_on_link_down(&f->sale, f->now);
    /* The QR stays up with a "Reconnecting..." line. */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK(!f->view.online);
    SB_CHECK_STR(f->view_upi, UPI);
    SB_CHECK_EQ_U(f->view.seconds_left, 200);

    advance(f, 200000); /* the countdown hits zero */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    SB_CHECK_EQ_I(f->view.state, SB_SALE_CHECKING);
    SB_CHECK(!f->view.online);
    /* No paid action and no not-paid action of any kind. */
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);

    /* An hour offline, with every key pressed: still checking, still silent. */
    for (i = 0; i < 36; i++) {
        char k[2] = { all_keys[i % (sizeof all_keys - 1)], '\0' };
        advance(f, 100000);
        keys(f, k);
        if (sb_sale_state(&f->sale) != SB_SALE_CHECKING || f->said_n != 0) {
            SB_FAIL("left CHECKING, or announced something, while offline");
            return;
        }
    }
    SB_CHECK_EQ_U(f->cancels, 0); /* nothing could be sent */

    /* The link returns. Case A: the payment had been confirmed meanwhile.
     * It is re-sent before "ready". */
    ev_paid(f, ref_of(f), "s_1", AMT, false, 3700);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_PAYMENT);
    SB_CHECK(!f->said[0].voice); /* older than 600 s: tone and screen only */

    /* Case B: it was not paid. Only now, on the server's word, "not paid". */
    to_showing(f);
    sb_sale_on_link_down(&f->sale, f->now);
    advance(f, 500000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_U(f->said_n, 0);
}

SB_TEST(r3_countdown_alone_never_ends_a_sale)
{
    fx_t *f = &F;

    /* Online the whole time, and the server silent. */
    to_showing(f);
    advance(f, (uint64_t)TTL * 1000u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    advance(f, 24u * 3600u * 1000u); /* a day */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    SB_CHECK_EQ_U(f->said_n, 0);
    /* A payment that arrives after our count ran out is still a payment. */
    ev_paid(f, ref_of(f), "s_1", AMT, false, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);

    /* A sale.qr with ttl 0 goes straight to "Checking payment...". */
    to_requesting(f);
    ev_qr(f, ref_of(f), "s_1", AMT, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
}

/* Offline, nothing the shopkeeper or the clock does reaches CLOSED or PAID. */
SB_TEST(r4_never_not_paid_while_the_link_is_down)
{
    fx_t *f = &F;
    unsigned long i;
    int start;

    srand(777u);
    for (start = 0; start < 2; start++) {
        if (start == 0) {
            to_showing(f);
        } else {
            to_checking(f);
        }
        sb_sale_on_link_down(&f->sale, f->now);
        for (i = 0; i < 100000ul; i++) {
            sb_sale_state_t st;

            if (rand() % 3 == 0) {
                advance(f, (uint64_t)(rand() % 20000));
            } else {
                static const char k[] = "0123456789.<EXRM";
                char one[2] = { k[(size_t)rand() % (sizeof k - 1)], '\0' };
                keys(f, one);
            }
            if (rand() % 50 == 0) {
                sb_sale_on_link_down(&f->sale, f->now); /* reported again */
            }
            st = sb_sale_state(&f->sale);
            if ((st != SB_SALE_SHOWING && st != SB_SALE_CHECKING) || f->said_n != 0 ||
                f->view.online) {
                SB_FAIL("the device left the sale on its own while offline");
                printf("    after %lu events, state %d\n", i, (int)st);
                return;
            }
        }
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
        SB_CHECK_EQ_U(f->cancels, 0);
        SB_CHECK_EQ_U(f->creates, 1);
    }
}

SB_TEST(r4_ready_without_the_sale_while_showing)
{
    fx_t *f = &F;

    /* The sale.closed was lost with the connection; "ready" is the server's word. */
    to_showing(f);
    sb_sale_on_link_down(&f->sale, f->now);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_I(f->view.end, SB_SALE_END_UNKNOWN);
    SB_CHECK_EQ_U(f->said_n, 0);

    /* The server lists some other sale: ours is over; the stray one is cancelled. */
    to_showing(f);
    ev_ready(f, "ffffffffffffffff", "s_9", 100, 50);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_STR(f->cancel_sale, "s_9");

    /* Still open: the QR stays and the server's seconds replace ours. */
    to_showing(f);
    advance(f, 120000);
    SB_CHECK_EQ_U(f->view.seconds_left, 180);
    sb_sale_on_link_down(&f->sale, f->now);
    advance(f, 5000);
    ev_ready(f, ref_of(f), "s_1", AMT, 171);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK(f->view.online);
    SB_CHECK_EQ_U(f->view.seconds_left, 171);
}

/* ---- late payments, alerts, the age rule ---------------------------- */

SB_TEST(late_payment_for_the_sale_on_screen)
{
    fx_t *f = &F;

    /* The sale expired; three seconds have not passed; the money arrives. */
    to_closed(f);
    ev_paid(f, ref_of(f), "s_1", AMT, true, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK(f->view.late);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_LATE_PAYMENT); /* a different phrase and tone */
    SB_CHECK_EQ_U(f->said[0].amount, AMT);
    SB_CHECK(f->said[0].voice);
    SB_CHECK(f->said[0].speak_amount);
    SB_CHECK_STR(sb_sale_notice_text(SB_SALE_SAY_LATE_PAYMENT), "Late payment received");
}

SB_TEST(late_payment_for_an_earlier_sale)
{
    fx_t *f = &F;
    char old_ref[SB_LINK_REF_SIZE];
    int st;

    for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
        /* Sale 1 expired and the device went on. */
        to_closed(f);
        put(old_ref, sizeof old_ref, ref_of(f));
        advance(f, SB_SALE_CLOSED_SHOW_MS);
        SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
        /* Bring it to each state with sale 2. */
        if (st != SB_SALE_IDLE) {
            keys(f, "80E");
            if (st == SB_SALE_ERROR) {
                ev_rejected(f, ref_of(f), SB_LINK_REJECT_BUSY);
            } else if (st != SB_SALE_REQUESTING) {
                ev_qr(f, ref_of(f), "s_2", 8000, TTL);
                if (st == SB_SALE_CHECKING) {
                    advance(f, (uint64_t)TTL * 1000u);
                } else if (st == SB_SALE_PAID) {
                    ev_paid(f, ref_of(f), "s_2", 8000, false, 0);
                } else if (st == SB_SALE_CLOSED) {
                    ev_closed(f, "s_2", SB_LINK_CLOSED_FAILED);
                }
            }
        }
        SB_REQUIRE((int)sb_sale_state(&f->sale) == st);
        f->said_n = 0;

        ev_paid(f, old_ref, "s_1", AMT, true, 12);
        /* Announced, shown as a notice, and the current screen stays. */
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), st);
        SB_REQUIRE(f->said_n == 1);
        SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_LATE_PAYMENT);
        SB_CHECK_EQ_U(f->said[0].amount, AMT);
        SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LATE_PAYMENT);
        SB_CHECK_EQ_U(f->view.notice_amount, AMT);
        SB_CHECK_STR(f->view.notice_amount_text, "125.50");
        if (st == SB_SALE_SHOWING) {
            SB_CHECK_STR(f->view_upi, UPI); /* the new customer's QR is untouched */
            SB_CHECK_EQ_U(f->view.amount, 8000);
        }
        /* The notice goes away by itself. */
        advance(f, 1000);
        if (sb_sale_state(&f->sale) == (sb_sale_state_t)st) {
            SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LATE_PAYMENT);
        }
        advance(f, SB_SALE_NOTICE_SHOW_MS);
        SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);
    }
}

/* A payment confirmed while the device was off: it has no memory of the sale. */
SB_TEST(payment_for_a_sale_the_device_does_not_remember)
{
    fx_t *f = &F;

    SB_REQUIRE(fx_init(f)); /* a fresh start: nothing remembered */
    /* The server re-sends what was not acknowledged, before "ready". */
    ev_paid(f, "0123456789abcdef", "s_77", 45000, false, 30);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_REQUIRE(f->said_n == 1); /* G3: the shopkeeper hears about it */
    SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_PAYMENT);
    SB_CHECK_EQ_U(f->said[0].amount, 45000);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_PAYMENT);
    SB_CHECK_STR(f->view.notice_amount_text, "450.00");
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_U(f->said_n, 1);
}

SB_TEST(age_rule_600_seconds)
{
    static const struct { uint32_t age; bool voice; } c[] = {
        { 0, true }, { 1, true }, { 599, true }, { 600, true },
        { 601, false }, { 3600, false }, { UINT32_MAX, false },
    };
    fx_t *f = &F;
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        /* For the sale on the screen. */
        to_showing(f);
        ev_paid(f, ref_of(f), "s_1", AMT, false, c[i].age);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID); /* shown either way */
        SB_REQUIRE(f->said_n == 1);
        SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_PAYMENT);
        if (!SB_CHECK_EQ_I(f->said[0].voice, c[i].voice)) {
            printf("    age %u\n", (unsigned)c[i].age);
        }
        SB_CHECK_EQ_U(f->said[0].amount, AMT);
        /* For another sale, late. */
        to_idle(f);
        ev_paid(f, "0123456789abcdef", "s_5", 900, true, c[i].age);
        SB_REQUIRE(f->said_n == 1);
        SB_CHECK_EQ_I(f->said[0].kind, SB_SALE_SAY_LATE_PAYMENT);
        SB_CHECK_EQ_I(f->said[0].voice, c[i].voice);
        SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LATE_PAYMENT); /* on screen either way */
    }
}

SB_TEST(repeat_key)
{
    fx_t *f = &F;
    int st;

    /* Nothing to repeat yet. */
    to_idle(f);
    keys(f, "RRR");
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);

    /* After a payment: the same announcement, marked as a repeat. */
    to_paid(f);
    keys(f, "R");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID); /* Repeat does not dismiss */
    SB_REQUIRE(f->said_n == 2);
    SB_CHECK_EQ_I(f->said[1].kind, SB_SALE_SAY_PAYMENT);
    SB_CHECK_EQ_U(f->said[1].amount, AMT);
    SB_CHECK(f->said[1].voice);
    SB_CHECK(f->said[1].speak_amount);
    SB_CHECK(f->said[1].repeat);
    SB_CHECK(!f->said[0].repeat);

    /* Later: only while no sale is open. A customer who has not paid could
     * otherwise make the box speak of a payment (S-B1). */
    for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
        to_paid(f);
        advance(f, SB_SALE_PAID_SHOW_MS);
        if (st != SB_SALE_IDLE) {
            keys(f, "80E");
            if (st == SB_SALE_ERROR) {
                ev_rejected(f, ref_of(f), SB_LINK_REJECT_BUSY);
            } else if (st != SB_SALE_REQUESTING) {
                ev_qr(f, ref_of(f), "s_2", 8000, TTL);
                if (st == SB_SALE_CHECKING) {
                    advance(f, (uint64_t)TTL * 1000u);
                } else if (st == SB_SALE_CLOSED) {
                    ev_closed(f, "s_2", SB_LINK_CLOSED_FAILED);
                } else if (st == SB_SALE_PAID) {
                    continue; /* covered above */
                }
            }
        }
        SB_REQUIRE((int)sb_sale_state(&f->sale) == st);
        f->said_n = 0;
        keys(f, "R");
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), st);
        if (st == SB_SALE_IDLE || st == SB_SALE_CLOSED) {
            SB_REQUIRE(f->said_n == 1);
            SB_CHECK_EQ_U(f->said[0].amount, AMT); /* the first sale's amount, not 80.00 */
            SB_CHECK(f->said[0].repeat);
            SB_CHECK_EQ_U(f->said[0].msg, 0); /* nothing is acknowledged by it */
            SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LAST);
            SB_CHECK_EQ_U(f->view.notice_amount, AMT);
            SB_CHECK_STR(sb_sale_notice_text(f->view.notice), "Last payment");
        } else {
            SB_CHECK_EQ_U(f->said_n, 0);
            SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);
        }
    }

    /* Forgotten after two minutes; the screen says so. */
    to_paid(f);
    advance(f, SB_SALE_REPEAT_MS - 100u);
    keys(f, "R");
    SB_CHECK_EQ_U(f->said_n, 2);
    SB_CHECK_STR(f->view.notice_ago, "2 minutes ago");
    advance(f, 100);
    keys(f, "R");
    SB_CHECK_EQ_U(f->said_n, 2);
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_NO_RECENT);
    to_idle(f);
    ev_paid(f, REF_A, "s_7", 7700, true, 500); /* the age is the payment's */
    advance(f, 40000);
    keys(f, "R");
    SB_CHECK_STR(f->view.notice_ago, "9 minutes ago");

    /* A tone-only announcement is repeated as it was. */
    to_showing(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 601);
    keys(f, "R");
    SB_REQUIRE(f->said_n == 2);
    SB_CHECK(!f->said[1].voice);
}

/* ---- a message is handled when it was heard (finding 1) --------------- */

static uint64_t paid_msg_of(const fx_t *f)
{
    return last_said(f)->msg;
}

SB_TEST(handled_is_not_said_before_the_sound_ends)
{
    fx_t *f = &F;
    int st;

    /* Everything that makes a sound: the sale says nothing about "handled". */
    for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
        to_state(f, (sb_sale_state_t)st);
        f->said_n = 0;
        f->handled_n = 0;
        ev_paid(f, REF_X, "s_9", 100, false, 1);
        ev_paid(f, REF_X, "s_9", 100, true, 4000);
        ev_alert(f, SB_LINK_ALERT_ORPHAN, 100);
        advance(f, 60000);
        SB_CHECK_EQ_U(f->said_n, 3);
        SB_CHECK_EQ_U(f->handled_n, 0);
        SB_CHECK(f->said[0].msg != 0u && f->said[1].msg == f->said[0].msg + 1u);
        SB_CHECK_EQ_U(f->said[2].msg, 900);
    }
    /* What makes no sound is handled at once: R1, and the wrong sale. */
    to_showing(f);
    ev_paid(f, ref_of(f), "s_1", AMT + 1u, false, 1);
    SB_CHECK_EQ_U(f->said_n, 0);
    SB_CHECK_EQ_U(f->handled_n, 1);
    advance(f, 3600000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR); /* somebody paid: until a key */
    to_showing(f);
    ev_paid(f, ref_of(f), "s_other", AMT, false, 1);
    SB_CHECK_EQ_U(f->handled_n, 1);
}

SB_TEST(unheard_on_the_paid_screen_waits_for_a_key)
{
    fx_t *f = &F;
    sb_sale_announce_t what;

    to_paid(f);
    what = *last_said(f);
    advance(f, 3000);
    sb_sale_unheard(&f->sale, &what, f->now);
    SB_CHECK(f->view.paid_silent);
    SB_CHECK(f->view.paid_waits);
    advance(f, 3600000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(f->handled_n, 0);
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_REQUIRE(f->handled_n == 1);
    SB_CHECK_EQ_U(f->handled[0], what.msg);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);

    /* A key in the first second was not for this: the payment stays, as a
     * notice, and the digit is not lost. */
    to_paid(f);
    what = *last_said(f);
    sb_sale_unheard(&f->sale, &what, f->now);
    advance(f, 500);
    keys(f, "7");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "7");
    SB_CHECK_EQ_U(f->handled_n, 0);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_PAYMENT);
    SB_CHECK(f->view.notice_waits);
    SB_CHECK(f->view.notice_silent);
    advance(f, SB_SALE_SEEN_MS);
    keys(f, "E");
    SB_CHECK_EQ_U(f->handled_n, 1);
    SB_CHECK_STR(f->view.entry, "7"); /* Enter was for the notice */
}

SB_TEST(unheard_over_another_screen_waits_for_enter)
{
    fx_t *f = &F;
    sb_sale_announce_t one, two;

    to_showing(f);
    ev_paid(f, REF_X, "s_8", 100, true, 5);
    one = *last_said(f);
    ev_paid(f, REF_X, "s_9", 200, true, 5);
    two = *last_said(f);
    sb_sale_unheard(&f->sale, &one, f->now);
    sb_sale_unheard(&f->sale, &two, f->now);
    sb_sale_unheard(&f->sale, &two, f->now); /* twice is once */
    advance(f, 60000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LATE_PAYMENT);
    SB_CHECK_EQ_U(f->view.notice_amount, 100);
    SB_CHECK_EQ_U(f->view.notice_more, 1);
    keys(f, "1X"); /* not Enter: for the sale below */
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_EQ_U(f->handled_n, 0);
    keys(f, "E");
    SB_REQUIRE(f->handled_n == 1);
    SB_CHECK_EQ_U(f->handled[0], one.msg);
    SB_CHECK_EQ_U(f->view.notice_amount, 200);
    keys(f, "E"); /* the next one has not been read yet */
    SB_CHECK_EQ_U(f->handled_n, 1);
    advance(f, SB_SALE_SEEN_MS);
    keys(f, "E");
    SB_REQUIRE(f->handled_n == 2);
    SB_CHECK_EQ_U(f->handled[1], two.msg);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
}

/* The notice of 8 seconds about the same payment must not cover the one that
 * asks for the key, or the first Enter is lost. */
SB_TEST(unheard_shows_at_once_what_to_press)
{
    fx_t *f = &F;
    sb_sale_announce_t one;

    to_showing(f);
    ev_paid(f, REF_X, "s_8", 100, true, 5);
    one = *last_said(f);
    SB_CHECK(!f->view.notice_waits);
    sb_sale_unheard(&f->sale, &one, f->now);
    SB_CHECK(f->view.notice_waits && f->view.notice_silent);
    SB_CHECK_EQ_U(f->view.notice_amount, 100);
    advance(f, SB_SALE_SEEN_MS);
    keys(f, "E");
    SB_REQUIRE(f->handled_n == 1);
    SB_CHECK_EQ_U(f->handled[0], one.msg);
    /* A newer payment's notice is not taken away. */
    ev_paid(f, REF_X, "s_9", 200, true, 5);
    one = *last_said(f);
    ev_paid(f, REF_X, "s_10", 200, true, 5);
    sb_sale_unheard(&f->sale, &one, f->now);
    SB_CHECK(!f->view.notice_waits);
}

/* Finding 10: what gets a tone only must not leave the screen by itself. */
SB_TEST(old_payments_and_alerts_stay_until_a_key)
{
    fx_t *f = &F;
    uint64_t msg;

    to_showing(f);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 601);
    SB_CHECK(f->view.paid_waits);
    advance(f, 3600000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);

    to_idle(f);
    ev_paid(f, REF_X, "s_7", 7700, true, 601);
    msg = paid_msg_of(f);
    ev_alert(f, SB_LINK_ALERT_MISMATCH, 5000);
    ev_paid(f, REF_X, "s_7", 8800, true, 599); /* spoken: a notice for some seconds */
    advance(f, 3600000);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_LATE_PAYMENT);
    SB_CHECK_EQ_U(f->view.notice_amount, 7700);
    SB_CHECK_EQ_U(f->view.notice_more, 1);
    SB_CHECK(f->view.notice_waits);
    SB_CHECK(!f->view.notice_silent);
    /* Its tone was heard: the server is told, the notice stays all the same. */
    sb_sale_heard(&f->sale, msg);
    advance(f, 100);
    SB_CHECK_EQ_U(f->view.notice_amount, 7700);
    keys(f, "E");
    SB_CHECK_EQ_U(f->handled_n, 0); /* reported by the speaker already */
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_ALERT_MISMATCH);
    advance(f, SB_SALE_SEEN_MS);
    keys(f, "E");
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);
}

SB_TEST(notices_never_overflow)
{
    fx_t *f = &F;
    sb_sale_announce_t what;
    unsigned i;

    to_idle(f);
    memset(&what, 0, sizeof what);
    what.kind = SB_SALE_SAY_PAYMENT;
    for (i = 1; i <= SB_SALE_KEEP_MAX + 10u; i++) {
        what.msg = 1000u + i;
        what.amount = i;
        sb_sale_unheard(&f->sale, &what, f->now);
    }
    SB_CHECK_EQ_U(f->view.notice_more, SB_SALE_KEEP_MAX - 1u);
    SB_CHECK_EQ_U(f->view.notice_amount, 11);
    /* One that the server does not wait for goes first. */
    sb_sale_heard(&f->sale, 1030);
    what.msg = 5000;
    sb_sale_unheard(&f->sale, &what, f->now);
    SB_CHECK_EQ_U(f->view.notice_amount, 11);
    for (i = 0; i < SB_SALE_KEEP_MAX; i++) {
        advance(f, SB_SALE_SEEN_MS);
        keys(f, "E");
    }
    SB_CHECK_EQ_U(f->handled_n, SB_SALE_KEEP_MAX);
    SB_CHECK_EQ_U(f->handled[0], 1011);
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_NONE);
}

/* ---- "unknown" and "closed" ------------------------------------------- */

SB_TEST(not_confirmed_stays_until_a_key)
{
    fx_t *f = &F;

    to_checking(f);
    ev_closed(f, "s_1", SB_LINK_CLOSED_UNKNOWN);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_I(f->view.end, SB_SALE_END_UNKNOWN);
    SB_CHECK_STR(sb_sale_end_text(f->view.end), "Not confirmed");
    SB_CHECK_EQ_U(f->said_n, 0);
    advance(f, 3600000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    keys(f, "4");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "4");

    /* A Cancel meant for "Checking payment..." does not wipe it away. */
    to_checking(f);
    ev_closed(f, "s_1", SB_LINK_CLOSED_UNKNOWN);
    advance(f, 500);
    keys(f, "X");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    advance(f, 500);
    keys(f, "X");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);

    /* If the payment turns up after all, it is announced. */
    to_checking(f);
    ev_closed(f, "s_1", SB_LINK_CLOSED_UNKNOWN);
    ev_paid(f, ref_of(f), "s_1", AMT, true, 80);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);
}

static void ev_ready_closed(fx_t *f, const char *sale, sb_link_closed_t reason)
{
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_READY;
    M.u.ready.time = 1798156800u;
    M.u.ready.cfg.min = 100;
    M.u.ready.cfg.max = 10000000;
    M.u.ready.has_closed = true;
    put(M.u.ready.closed_sale, sizeof M.u.ready.closed_sale, sale);
    M.u.ready.closed_reason = reason;
    sb_sale_on_message(&f->sale, &M, f->now);
}

SB_TEST(ready_tells_how_the_sale_ended)
{
    static const struct { sb_link_closed_t reason; sb_sale_end_t end; } c[] = {
        { SB_LINK_CLOSED_EXPIRED, SB_SALE_END_EXPIRED },
        { SB_LINK_CLOSED_CANCELLED, SB_SALE_END_CANCELLED },
        { SB_LINK_CLOSED_FAILED, SB_SALE_END_FAILED },
        { SB_LINK_CLOSED_UNKNOWN, SB_SALE_END_UNKNOWN },
    };
    fx_t *f = &F;
    unsigned i;

    for (i = 0; i < 2u * sizeof c / sizeof c[0]; i++) {
        if (i % 2u == 0u) {
            to_showing(f);
        } else {
            to_checking(f);
        }
        sb_sale_on_link_down(&f->sale, f->now);
        ev_ready_closed(f, "s_1", c[i / 2u].reason);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
        SB_CHECK_EQ_I(f->view.end, c[i / 2u].end);
        /* Another sale's reason says nothing about this one. */
        to_showing(f);
        ev_ready_closed(f, "s_0", c[i / 2u].reason);
        SB_CHECK_EQ_I(f->view.end, SB_SALE_END_UNKNOWN);
    }
    /* With no sale here, it is not news. */
    to_idle(f);
    ev_ready_closed(f, "s_1", SB_LINK_CLOSED_EXPIRED);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
}

/* The server may ask the gateway for about 90 s. */
SB_TEST(checking_has_no_time_limit_and_can_be_cancelled)
{
    fx_t *f = &F;

    to_checking(f);
    advance(f, 95000);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
    keys(f, "XX");
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_STR(f->cancel_sale, "s_1");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING); /* the server decides */
    SB_CHECK(f->view.cancelling);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 0); /* it was paid after all */
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
}

/* ---- a test gateway (S-m7) -------------------------------------------- */

SB_TEST(test_gateway_is_marked_everywhere)
{
    fx_t *f = &F;
    sb_clip_id_t clips[SB_SALE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;

    to_idle(f);
    SB_CHECK(!f->view.test);
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_READY;
    M.u.ready.cfg.min = 100;
    M.u.ready.cfg.max = 10000000;
    M.u.ready.cfg.test = true;
    sb_sale_on_message(&f->sale, &M, f->now);
    SB_CHECK(f->view.test);
    keys(f, "125.50E");
    SB_CHECK(f->view.test);
    ev_qr(f, ref_of(f), "s_1", AMT, TTL);
    SB_CHECK(f->view.test);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 1);
    SB_CHECK(f->view.test);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK(f->said[0].test);
    SB_CHECK(sb_sale_announce_clips(&f->said[0], clips, SB_SALE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK(n > 1u && clips[0] == SB_CLIP_EN_TEST);
    keys(f, "R");
    SB_REQUIRE(f->said_n == 2);
    SB_CHECK(f->said[1].test);

    /* A payment that waited comes before the first "ready": its Repeat, after
     * it, has the shop's language and the mark all the same. */
    SB_REQUIRE(fx_init(f));
    ev_paid(f, REF_X, "s_1", AMT, false, 1);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK(!f->said[0].test); /* not known yet: sb_announce waits for it */
    memset(&M, 0, sizeof M);
    M.type = SB_LINK_MSG_READY;
    M.u.ready.cfg.min = 100;
    M.u.ready.cfg.max = 10000000;
    M.u.ready.cfg.lang = SB_LANG_MODE_HI;
    M.u.ready.cfg.test = true;
    sb_sale_on_message(&f->sale, &M, f->now);
    keys(f, "R");
    SB_REQUIRE(f->said_n == 2);
    SB_CHECK(f->said[1].test);
    SB_CHECK_EQ_I(f->said[1].lang, SB_LANG_MODE_HI);
}

/* ---- reconnects, restarts, cancels ---------------------------------- */

SB_TEST(enter_while_the_link_is_down)
{
    fx_t *f = &F;
    char ref[SB_LINK_REF_SIZE];

    SB_REQUIRE(fx_init(f)); /* never been online */
    keys(f, "50E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->creates, 0); /* nothing could be sent */
    SB_CHECK(!f->view.online);
    /* The link comes up within the 10 s: the request goes out. */
    advance(f, 4000);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_U(f->creates, 1);
    SB_CHECK_EQ_U(f->create_amount, 5000);
    put(ref, sizeof ref, f->create_ref);
    ev_qr(f, ref, "s_1", 5000, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);

    /* It does not: "Server not reachable" after 10 s. */
    SB_REQUIRE(fx_init(f));
    keys(f, "50E");
    advance(f, SB_SALE_REQUEST_TIMEOUT_MS);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_UNREACHABLE);
    SB_CHECK_EQ_U(f->creates, 0);

    /* send_create refuses (the link dropped between "ready" and Enter). */
    to_idle(f);
    f->link_ok = false;
    keys(f, "50E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->creates, 1);
    f->link_ok = true;
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_U(f->creates, 2); /* tried again on the new connection */
}

SB_TEST(reconnect_while_requesting_resends_the_same_request)
{
    fx_t *f = &F;
    char ref[SB_LINK_REF_SIZE];

    to_requesting(f);
    put(ref, sizeof ref, f->create_ref);
    advance(f, 6000);
    sb_sale_on_link_down(&f->sale, f->now);
    advance(f, 2000);
    ev_ready(f, NULL, NULL, 0, 0); /* the server never saw it */
    SB_CHECK_EQ_U(f->creates, 2);
    SB_CHECK_STR(f->create_ref, ref); /* the same ref: never a second sale */
    SB_CHECK_EQ_U(f->create_amount, AMT);
    /* The 10 s start again from the new request. */
    advance(f, SB_SALE_REQUEST_TIMEOUT_MS - 100u);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    ev_qr(f, ref, "s_1", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);

    /* The server did see it: "ready" carries the sale. */
    to_requesting(f);
    sb_sale_on_link_down(&f->sale, f->now);
    ev_ready(f, ref_of(f), "s_1", AMT, 250);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_U(f->view.seconds_left, 250);
    SB_CHECK_EQ_U(f->creates, 1);
}

SB_TEST(restart_during_a_sale)
{
    fx_t *f = &F;

    /* A new device object: it knows nothing. "ready" lists the open sale. */
    SB_REQUIRE(fx_init(f));
    ev_ready(f, REF_A, "s_1", AMT, 140);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_STR(f->view_upi, UPI);
    SB_CHECK_EQ_U(f->view.amount, AMT);
    SB_CHECK_EQ_U(f->view.seconds_left, 140);
    SB_CHECK_EQ_U(f->creates, 0);
    SB_CHECK_EQ_U(f->cancels, 0);
    /* From here it is an ordinary sale: R1 holds with the adopted amount. */
    ev_paid(f, REF_A, "s_1", AMT + 1u, false, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_U(f->said_n, 0);

    SB_REQUIRE(fx_init(f));
    ev_ready(f, REF_A, "s_1", AMT, 140);
    ev_paid(f, REF_A, "s_1", AMT, false, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);

    /* A payment missed during the restart is re-sent first; then "ready"
     * has no open sale. */
    SB_REQUIRE(fx_init(f));
    ev_paid(f, REF_A, "s_1", AMT, false, 20);
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_U(payments_said(f), 1);

    /* No restart, in fact: the device remembers asking for this sale, with
     * another amount. R1: "Amount mismatch", no QR, and the sale is cancelled. */
    to_closed(f);
    advance(f, SB_SALE_CLOSED_SHOW_MS);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
    ev_ready(f, ref_of(f), "s_1", AMT + 500u, 140);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_AMOUNT_MISMATCH);
    SB_CHECK_EQ_U(f->view.upi_len, 0);
    SB_CHECK_EQ_U(f->cancels, 1);
    ev_paid(f, ref_of(f), "s_1", AMT + 500u, false, 0);
    SB_CHECK_EQ_U(f->said_n, 0);
    /* With the amount it asked for, the sale is shown again. */
    to_closed(f);
    advance(f, SB_SALE_CLOSED_SHOW_MS);
    ev_ready(f, ref_of(f), "s_1", AMT, 140);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    ev_paid(f, ref_of(f), "s_1", AMT, false, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(payments_said(f), 1);

    /* If the shopkeeper is already typing, the old sale is cancelled, not shown. */
    SB_REQUIRE(fx_init(f));
    keys(f, "12");
    ev_ready(f, REF_A, "s_1", AMT, 140);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "12");
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_STR(f->cancel_sale, "s_1");
}

SB_TEST(a_request_given_up_is_cancelled_if_the_server_opened_it)
{
    fx_t *f = &F;
    char ref[SB_LINK_REF_SIZE];

    /* The request timed out, but it had reached the server. */
    to_requesting(f);
    put(ref, sizeof ref, f->create_ref);
    advance(f, SB_SALE_REQUEST_TIMEOUT_MS);
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_ERROR);
    /* Its sale.qr arrives late, while the error is showing. */
    ev_qr(f, ref, "s_1", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_STR(f->cancel_sale, "s_1");
    /* Back on the amount screen with the line emptied: "ready" lists that
     * sale. It is not a restart: it is cancelled, not shown. */
    keys(f, "X");
    keys(f, "X");
    SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
    SB_CHECK_STR(f->view.entry, "");
    ev_ready(f, ref, "s_1", AMT, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_U(f->cancels, 2);

    /* A sale.qr nobody asked for is cancelled in every state but never shown. */
    {
        int st;
        for (st = SB_SALE_IDLE; st <= SB_SALE_ERROR; st++) {
            to_state(f, (sb_sale_state_t)st);
            ev_qr(f, "ffffffffffffffff", "s_stray", 100, TTL);
            SB_CHECK_EQ_I(sb_sale_state(&f->sale), st);
            SB_CHECK_EQ_U(f->cancels, 1);
            SB_CHECK_STR(f->cancel_sale, "s_stray");
        }
    }
}

SB_TEST(cancel_while_offline)
{
    fx_t *f = &F;

    to_showing(f);
    sb_sale_on_link_down(&f->sale, f->now);
    keys(f, "X");
    SB_CHECK_EQ_U(f->cancels, 0); /* cannot be sent */
    SB_CHECK(f->view.cancelling);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING); /* and nothing is assumed */
    /* The link returns and the sale is still open: the cancel goes out now, once. */
    ev_ready(f, ref_of(f), "s_1", AMT, 200);
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    ev_closed(f, "s_1", SB_LINK_CLOSED_CANCELLED);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);

    /* The link returns and the sale is gone. The cancel never went out, so
     * nobody has said "cancelled": somebody may have paid. */
    to_showing(f);
    sb_sale_on_link_down(&f->sale, f->now);
    keys(f, "X");
    ev_ready(f, NULL, NULL, 0, 0);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CLOSED);
    SB_CHECK_EQ_I(f->view.end, SB_SALE_END_UNKNOWN);

    /* A cancel that was sent on a connection that then dropped is sent again. */
    to_showing(f);
    keys(f, "X");
    SB_CHECK_EQ_U(f->cancels, 1);
    sb_sale_on_link_down(&f->sale, f->now);
    ev_ready(f, ref_of(f), "s_1", AMT, 200);
    SB_CHECK_EQ_U(f->cancels, 2);

    /* Cancel in CHECKING asks the server too. */
    to_checking(f);
    keys(f, "X");
    SB_CHECK_EQ_U(f->cancels, 1);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_CHECKING);
}

/* ---- the rest ------------------------------------------------------- */

SB_TEST(qr_too_long_for_the_screen)
{
    fx_t *f = &F;
    static char upi[SB_LINK_UPI_SIZE];

    memset(upi, 'x', sizeof upi);
    memcpy(upi, "upi://", 6);
    upi[425] = '\0';
    to_requesting(f);
    ev_qr_upi(f, ref_of(f), "s_1", AMT, upi, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_U(f->view.upi_len, 425);
    SB_CHECK_MEM(f->view_upi, upi, 425);

    upi[425] = 'x';
    upi[426] = '\0';
    to_requesting(f);
    ev_qr_upi(f, ref_of(f), "s_1", AMT, upi, TTL);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_QR_TOO_LONG);
    SB_CHECK_EQ_U(f->cancels, 1); /* a QR nobody can see must not stay payable */
    SB_CHECK_EQ_U(f->view.upi_len, 0);

    /* The longest the protocol allows, with a screen that could draw it. */
    {
        sb_sale_io_t io = f->sale.io;
        memset(upi, 'y', 512);
        memcpy(upi, "upi://", 6);
        upi[512] = '\0';
        SB_REQUIRE(sb_sale_init(&f->sale, &io, 100000)); /* clamped to 512 */
        f->creates = 0;
        ev_ready(f, NULL, NULL, 0, 0);
        keys(f, "125.50E");
        ev_qr_upi(f, ref_of(f), "s_1", AMT, upi, TTL);
        SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
        SB_CHECK_EQ_U(f->view.upi_len, 512);
        SB_CHECK_MEM(f->view_upi, upi, 512);
    }
}

SB_TEST(cfg_from_ready_is_applied)
{
    fx_t *f = &F;

    SB_REQUIRE(fx_init(f));
    ev_ready_cfg(f, NULL, NULL, 0, 0, 5000, 200000, SB_LANG_MODE_HI);
    SB_CHECK(f->view.online);
    SB_CHECK_EQ_U(f->view.min, 5000);
    SB_CHECK_EQ_U(f->view.max, 200000);
    SB_CHECK_STR(f->view_payee, "Test Shop");
    keys(f, "49.99E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_TOO_LOW);
    keys(f, "<<<<<2000.01");
    SB_CHECK_EQ_I(f->view.hint, SB_SALE_HINT_TOO_HIGH);
    keys(f, "E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->create_amount, 200000);
    ev_qr(f, ref_of(f), "s_1", 200000, TTL);
    ev_paid(f, ref_of(f), "s_1", 200000, false, 0);
    SB_REQUIRE(f->said_n == 1);
    SB_CHECK_EQ_I(f->said[0].lang, SB_LANG_MODE_HI);
    SB_CHECK_STR(f->view.amount_text, "2,000.00");
}

SB_TEST(amount_screen_keys)
{
    fx_t *f = &F;
    unsigned shows;

    to_idle(f);
    keys(f, "99999.5");
    SB_CHECK_STR(f->view.entry, "99,999.5");
    keys(f, "<<");
    SB_CHECK_STR(f->view.entry, "99,999");
    /* Cancel empties the line. */
    keys(f, "X");
    SB_CHECK_STR(f->view.entry, "");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_IDLE);
    SB_CHECK_EQ_U(f->cancels, 0); /* nothing to cancel at the server */
    /* Menu is passed on, from the amount screen only. */
    keys(f, "M");
    SB_CHECK_EQ_U(f->menus, 1);
    to_showing(f);
    keys(f, "M");
    SB_CHECK_EQ_U(f->menus, 0);
    /* Digits typed while a QR is showing do not start another amount. */
    keys(f, "123.<E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_SHOWING);
    SB_CHECK_EQ_U(f->creates, 1);
    /* Nothing is redrawn when nothing changed. */
    shows = f->shows;
    keys(f, "5");
    sb_sale_tick(&f->sale, f->now);
    SB_CHECK_EQ_U(f->shows, shows);
    /* Keys in REQUESTING are ignored: the request stands. */
    to_requesting(f);
    keys(f, "0123456789.<EXM");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
    SB_CHECK_EQ_U(f->creates, 1);
    SB_CHECK_EQ_U(f->cancels, 0);
    /* Key codes that do not exist do nothing. */
    sb_sale_on_key(&f->sale, SB_KEY_NONE, f->now);
    sb_sale_on_key(&f->sale, SB_KEY_COUNT, f->now);
    sb_sale_on_key(&f->sale, (sb_key_t)-3, f->now);
    sb_sale_on_key(&f->sale, (sb_key_t)1000, f->now);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_REQUESTING);
}

SB_TEST(every_sale_gets_a_new_reference)
{
    fx_t *f = &F;
    char refs[40][SB_LINK_REF_SIZE];
    int i, k;

    to_idle(f);
    for (i = 0; i < 40; i++) {
        keys(f, "10E");
        SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_REQUESTING);
        put(refs[i], sizeof refs[i], f->create_ref);
        SB_CHECK(sb_link_is_hex(refs[i], 16));
        for (k = 0; k < i; k++) {
            SB_CHECK(strcmp(refs[i], refs[k]) != 0);
        }
        ev_qr(f, refs[i], "s_n", 1000, TTL);
        ev_closed(f, "s_n", SB_LINK_CLOSED_EXPIRED);
        keys(f, "X");
        SB_REQUIRE(sb_sale_state(&f->sale) == SB_SALE_IDLE);
    }
    /* R1 still holds for the last 16 of them ... */
    for (i = 40 - (int)SB_SALE_HISTORY; i < 40; i++) {
        f->said_n = 0;
        ev_paid(f, refs[i], "s_n", 999, true, 0);
        SB_CHECK_EQ_U(f->said_n, 0);
        ev_paid(f, refs[i], "s_n", 1000, true, 0);
        SB_CHECK_EQ_U(f->said_n, 1);
    }
    /* ... and an older one is announced as the server states it. */
    f->said_n = 0;
    ev_paid(f, refs[0], "s_n", 1000, true, 0);
    SB_CHECK_EQ_U(f->said_n, 1);

    /* No random number: no request, and it says so. */
    to_idle(f);
    f->fail_random = true;
    keys(f, "10E");
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_ERROR);
    SB_CHECK_EQ_I(f->view.error, SB_SALE_ERR_DEVICE);
    SB_CHECK_EQ_U(f->creates, 0);
}

SB_TEST(second_payment_while_paid_is_showing)
{
    fx_t *f = &F;

    to_paid(f);
    ev_paid(f, "0123456789abcdef", "s_other", 3300, false, 2);
    SB_CHECK_EQ_I(sb_sale_state(&f->sale), SB_SALE_PAID);
    SB_CHECK_EQ_U(f->view.amount, AMT); /* the screen still shows the first */
    SB_CHECK_EQ_I(f->view.notice, SB_SALE_SAY_PAYMENT);
    SB_CHECK_EQ_U(f->view.notice_amount, 3300);
    SB_REQUIRE(f->said_n == 2);
    SB_CHECK_EQ_U(f->said[1].amount, 3300);
    /* Repeat says the newest one. */
    keys(f, "R");
    SB_CHECK_EQ_U(last_said(f)->amount, 3300);
}

SB_TEST(announcement_to_clips)
{
    fx_t *f = &F;
    sb_clip_id_t got[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    sb_clip_id_t want[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    sb_sale_announce_t a;
    size_t n = 99, m = 0;
    int mode;

    /* A real payment, end to end: the clips are the voice component's list
     * for "payment received" with exactly the amount of the sale. */
    for (mode = SB_LANG_MODE_EN; mode <= SB_LANG_MODE_EN_HI; mode++) {
        SB_REQUIRE(fx_init(f));
        ev_ready_cfg(f, NULL, NULL, 0, 0, 100, 10000000, (sb_lang_mode_t)mode);
        keys(f, "125.50E");
        ev_qr(f, ref_of(f), "s_1", AMT, TTL);
        ev_paid(f, ref_of(f), "s_1", AMT, false, 3);
        SB_REQUIRE(f->said_n == 1);
        SB_CHECK(sb_sale_announce_clips(&f->said[0], got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
        SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, (sb_lang_mode_t)mode, AMT, want,
                                     SB_VOICE_ANNOUNCE_MAX_CLIPS, &m) == SB_VOICE_OK);
        SB_CHECK(n > 1);
        SB_CHECK_EQ_U(n, m);
        SB_CHECK_MEM(got, want, m * sizeof want[0]);
    }

    /* A late payment uses the other sentence. */
    memset(&a, 0, sizeof a);
    a.kind = SB_SALE_SAY_LATE_PAYMENT;
    a.amount = 100000;
    a.voice = true;
    a.speak_amount = true;
    a.lang = SB_LANG_MODE_HI;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_REQUIRE(sb_voice_announce(SB_VOICE_LATE_PAYMENT_RECEIVED, SB_LANG_MODE_HI, 100000, want,
                                 SB_VOICE_ANNOUNCE_MAX_CLIPS, &m) == SB_VOICE_OK);
    SB_CHECK_EQ_U(n, m);
    SB_CHECK_MEM(got, want, m * sizeof want[0]);
    a.kind = SB_SALE_SAY_PAYMENT;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK(n != m || memcmp(got, want, m * sizeof want[0]) != 0);

    /* Older than 600 s: no clips at all, only the tone. */
    a.voice = false;
    n = 99;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK_EQ_U(n, 0);

    /* Alerts: their own sentence, and never an amount. */
    a.voice = true;
    a.speak_amount = false;
    a.amount = 123456;
    a.lang = SB_LANG_MODE_EN;
    a.kind = SB_SALE_SAY_ALERT_MISMATCH;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_REQUIRE(sb_voice_announce(SB_VOICE_AMOUNT_MISMATCH, SB_LANG_MODE_EN, SB_VOICE_NO_AMOUNT,
                                 want, SB_VOICE_ANNOUNCE_MAX_CLIPS, &m) == SB_VOICE_OK);
    SB_CHECK_EQ_U(n, m);
    SB_CHECK_MEM(got, want, m * sizeof want[0]);
    a.kind = SB_SALE_SAY_ALERT_ORPHAN;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_REQUIRE(sb_voice_announce(SB_VOICE_UNMATCHED_PAYMENT, SB_LANG_MODE_EN, SB_VOICE_NO_AMOUNT,
                                 want, SB_VOICE_ANNOUNCE_MAX_CLIPS, &m) == SB_VOICE_OK);
    SB_CHECK_EQ_U(n, m);
    SB_CHECK_MEM(got, want, m * sizeof want[0]);

    /* An amount that cannot be spoken: the sentence alone, never a wrong number. */
    a.kind = SB_SALE_SAY_PAYMENT;
    a.speak_amount = true;
    a.amount = 0;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_REQUIRE(sb_voice_announce(SB_VOICE_PAYMENT_RECEIVED, SB_LANG_MODE_EN, SB_VOICE_NO_AMOUNT,
                                 want, SB_VOICE_ANNOUNCE_MAX_CLIPS, &m) == SB_VOICE_OK);
    SB_CHECK_EQ_U(n, m);
    SB_CHECK_MEM(got, want, m * sizeof want[0]);
    a.amount = SB_PAISE_HARD_MAX + 1u;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK_EQ_U(n, m);
    a.amount = SB_PAISE_HARD_MAX;
    a.lang = SB_LANG_MODE_EN_HI;
    SB_CHECK(sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK(n > m && n <= SB_VOICE_ANNOUNCE_MAX_CLIPS);

    /* Refusals leave the count at zero. */
    n = 99;
    SB_CHECK(!sb_sale_announce_clips(&a, got, 3, &n)); /* no room */
    SB_CHECK_EQ_U(n, 0);
    n = 99;
    SB_CHECK(!sb_sale_announce_clips(NULL, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK_EQ_U(n, 0);
    SB_CHECK(!sb_sale_announce_clips(&a, NULL, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK(!sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, NULL));
    a.kind = SB_SALE_SAY_MISMATCH; /* a notice, not an announcement */
    SB_CHECK(!sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    a.kind = SB_SALE_SAY_NONE;
    SB_CHECK(!sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    a.kind = (sb_sale_say_t)77;
    SB_CHECK(!sb_sale_announce_clips(&a, got, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n));
    SB_CHECK_EQ_U(n, 0);
}

SB_TEST(words_exist_for_everything)
{
    int i;

    for (i = SB_SALE_IDLE; i <= SB_SALE_ERROR; i++) {
        SB_CHECK(strlen(sb_sale_state_text((sb_sale_state_t)i)) > 0);
    }
    for (i = SB_SALE_ERR_UNREACHABLE; i <= SB_SALE_ERR_DEVICE; i++) {
        SB_CHECK(strlen(sb_sale_error_text((sb_sale_error_t)i)) > 0);
    }
    for (i = SB_SALE_END_EXPIRED; i <= SB_SALE_END_UNKNOWN; i++) {
        SB_CHECK(strlen(sb_sale_end_text((sb_sale_end_t)i)) > 0);
    }
    for (i = SB_SALE_HINT_ENTER_AMOUNT; i <= SB_SALE_HINT_TWO_DECIMALS; i++) {
        SB_CHECK(strlen(sb_sale_hint_text((sb_sale_hint_t)i)) > 0);
    }
    for (i = SB_SALE_SAY_PAYMENT; i <= SB_SALE_SAY_MISMATCH; i++) {
        SB_CHECK(strlen(sb_sale_notice_text((sb_sale_say_t)i)) > 0);
    }
    SB_CHECK_STR(sb_sale_error_text(SB_SALE_ERR_NONE), "");
    SB_CHECK_STR(sb_sale_state_text((sb_sale_state_t)99), "");
    SB_CHECK_STR(sb_sale_hint_text(SB_SALE_HINT_NONE), "");
    SB_CHECK_STR(sb_sale_notice_text(SB_SALE_SAY_NONE), "");
    /* The exact words the design documents use. */
    SB_CHECK_STR(sb_sale_state_text(SB_SALE_REQUESTING), "Getting QR...");
    SB_CHECK_STR(sb_sale_state_text(SB_SALE_CHECKING), "Checking payment...");
    SB_CHECK_STR(sb_sale_state_text(SB_SALE_SHOWING), "Scan & Pay with any UPI app");
    SB_CHECK_STR(SB_SALE_TEXT_RECONNECTING, "Reconnecting...");
}

int main(void)
{
    sb_test_begin("sale (state machine of architecture 6.3)");
    SB_RUN(constants_are_those_of_the_documents);
    SB_RUN(init_and_first_screen);
    SB_RUN(row_idle_enter_with_a_valid_amount);
    SB_RUN(row_idle_enter_without_a_valid_amount);
    SB_RUN(row_requesting_sale_qr);
    SB_RUN(row_requesting_sale_rejected);
    SB_RUN(row_requesting_no_answer_in_10_s);
    SB_RUN(row_showing_sale_paid);
    SB_RUN(row_showing_sale_closed);
    SB_RUN(row_showing_cancel_key_waits_for_the_server);
    SB_RUN(row_showing_countdown_reaches_zero);
    SB_RUN(row_checking);
    SB_RUN(row_paid_5_s_or_any_key);
    SB_RUN(row_closed_3_s_or_any_key);
    SB_RUN(row_error_30_s_or_any_key);
    SB_RUN(matrix_every_state_every_event);
    SB_RUN(r1_sale_qr_with_another_amount);
    SB_RUN(r1_sale_paid_with_another_amount);
    SB_RUN(r1_applies_to_remembered_past_sales);
    SB_RUN(r1_memory_is_not_used_up_by_one_sale);
    SB_RUN(r1_our_ref_but_another_sale_id);
    SB_RUN(r2_nothing_but_sale_paid_announces_a_payment);
    SB_RUN(r2_alerts_are_never_a_success_announcement);
    SB_RUN(r3_r4_link_drops_while_showing_then_countdown_hits_zero);
    SB_RUN(r3_countdown_alone_never_ends_a_sale);
    SB_RUN(r4_never_not_paid_while_the_link_is_down);
    SB_RUN(r4_ready_without_the_sale_while_showing);
    SB_RUN(late_payment_for_the_sale_on_screen);
    SB_RUN(late_payment_for_an_earlier_sale);
    SB_RUN(payment_for_a_sale_the_device_does_not_remember);
    SB_RUN(age_rule_600_seconds);
    SB_RUN(repeat_key);
    SB_RUN(handled_is_not_said_before_the_sound_ends);
    SB_RUN(unheard_on_the_paid_screen_waits_for_a_key);
    SB_RUN(unheard_over_another_screen_waits_for_enter);
    SB_RUN(unheard_shows_at_once_what_to_press);
    SB_RUN(old_payments_and_alerts_stay_until_a_key);
    SB_RUN(notices_never_overflow);
    SB_RUN(not_confirmed_stays_until_a_key);
    SB_RUN(ready_tells_how_the_sale_ended);
    SB_RUN(checking_has_no_time_limit_and_can_be_cancelled);
    SB_RUN(test_gateway_is_marked_everywhere);
    SB_RUN(enter_while_the_link_is_down);
    SB_RUN(reconnect_while_requesting_resends_the_same_request);
    SB_RUN(restart_during_a_sale);
    SB_RUN(a_request_given_up_is_cancelled_if_the_server_opened_it);
    SB_RUN(cancel_while_offline);
    SB_RUN(qr_too_long_for_the_screen);
    SB_RUN(cfg_from_ready_is_applied);
    SB_RUN(amount_screen_keys);
    SB_RUN(every_sale_gets_a_new_reference);
    SB_RUN(second_payment_while_paid_is_showing);
    SB_RUN(announcement_to_clips);
    SB_RUN(words_exist_for_everything);
    return sb_test_end();
}
