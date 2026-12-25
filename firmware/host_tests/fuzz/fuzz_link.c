/*
 * fuzz_link.c - the device link with the sale machine behind it, wired as in
 * firmware/main/app.c, against two servers:
 *
 *   link   a hostile network. Frames of every kind reach the device: good,
 *          changed, cut, replayed, for the wrong direction or number, and
 *          properly sealed ones whose payload is damaged or makes no sense at
 *          this moment.
 *   sale   a server that follows docs/protocol.md and architecture.md
 *          section 5, a customer who pays or does not, and everything that can
 *          go wrong between them: lost connections at any point, power cuts,
 *          a flash that does not store, late, double and wrong payments.
 *
 * Checked after every step, from the text of the two documents:
 *
 *   - nothing is delivered but the payload of an authentic frame: this session's
 *     key, the server's direction byte, the next number, untouched. Anything
 *     else closes the connection with the code of section 8 (protocol 4);
 *   - "paid" is said and shown only while an authentic sale.paid is being
 *     delivered, with its amount, and never if the device asked for another
 *     amount (protocol 5.3, G1);
 *   - a number is delivered once; a number that is stored is never announced
 *     again, also after a restart; stored numbers only go up; no ack for a
 *     number that is not stored (protocol 6, G2);
 *   - "not paid" is shown only on the server's word (protocol 5.3, G6);
 *   - the session key is zero whenever there is no session;
 *   - every frame the device sends has the right tag and number;
 *   - what is typed is what the server is asked for;
 *   - at the end a server that behaves gets the device back to READY, nothing
 *     confirmed was lost (G3), no QR is payable unseen, and a new sale works
 *     from the keys to the announcement.
 *
 * Findings that can be passed over with -k:
 *   repeat-in-sale  Repeat says "Payment received" while a sale is unpaid
 *   first-digit     the digit that leaves the Paid screen is not entered
 *   sound-cut       the number is stored before the sound has ended
 *   low-number      a number below the stored one is acknowledged in silence
 */
#include "fuzz.h"
#include "messages.h"

#include "link_harness.h"
#include "sb_menu.h"
#include "sb_sale.h"
#include "sb_ui.h"
#include "sb_voice.h"

#include <stdarg.h>
#include <stdlib.h>

#define ASKED_MAX SB_SALE_HISTORY
#define FRAME_MAX (SB_LINK_MAX_FRAME + 64u)
#define JSON_MAX 1400u
#define OLD_FRAMES 6u
#define SALES_MAX 24u
#define OUT_MAX 48u
#define QUEUE_MAX 64u
#define SEEN_MAX 64u

typedef enum { AT_REST = 0, IN_KEY, IN_TICK, IN_MESSAGE, IN_DOWN } cause_t;
typedef enum { OPEN = 0, PAID, EXPIRED, CANCELLED } srv_state_t;

typedef struct {
    char id[32];
    char ref[17];
    uint64_t amount;
    char upi[64];
    srv_state_t state;
    uint64_t ends; /* server time, ms */
} srv_sale_t;

/* A reliable message in the server's outbox. */
typedef struct {
    bool paid; /* sale.paid, or an alert */
    int sale;
    uint64_t amount;
    bool late;
    uint64_t born; /* server time, ms */
    bool acked;
    unsigned heard;     /* announcements that were not cut off */
    unsigned excused;   /* power cuts between the announcement and the store */
    unsigned cut;       /* announcements that a power cut ended */
    uint64_t sound_end; /* server time, ms */
} srv_out_t;

typedef struct {
    harness_t h; /* first: it is the ctx of the link's callbacks */
    sb_sale_t sale;
    sb_menu_t menu;
    sb_ui_screen_t screen;

    /* Flash: survives a power cut. */
    bool has_stored;
    uint64_t stored;

    /* Reliable numbers the device has handled since it was new. */
    bool seen_all; /* the list is complete */
    uint64_t seen[SEEN_MAX];
    size_t seen_n;

    /* This power cycle, as this test sees it. */
    bool has_highest;
    uint64_t highest;
    uint64_t accepted; /* server frames accepted in this session */
    bool proved;       /* the right "welcome" was sent on this connection */
    bool foreign;      /* the challenge was not this server's */
    sb_lang_mode_t lang;
    struct {
        char ref[17];
        uint64_t amount;
    } asked[ASKED_MAX];
    size_t asked_next;

    /* What is happening now. */
    cause_t cause;
    bool delivering;
    sb_link_msg_t msg;
    unsigned said;
    bool repeat_key;
    bool has_last;
    sb_sale_announce_t last;
    sb_sale_state_t shown;
    unsigned delivered;

    /* The model of a server. */
    bool model;
    bool overrun;
    uint64_t clock; /* server time, ms; does not restart with the device */
    srv_sale_t sales[SALES_MAX];
    size_t sales_n;
    srv_out_t out[OUT_MAX]; /* message number = index + 1 + base */
    size_t out_n;
    uint64_t base;
    uint64_t sent; /* highest number sent on this connection */
    char to_device[QUEUE_MAX][JSON_MAX];
    size_t to_first, to_n;
    char to_server[QUEUE_MAX][JSON_MAX];
    size_t from_first, from_n;

    /* Frames of the past, for replays. */
    uint8_t old[OLD_FRAMES][FRAME_MAX];
    size_t old_len[OLD_FRAMES];
    size_t old_next;
} dev_t;

static dev_t D;

/* ---- what the device asked for --------------------------------------- */

static const uint64_t *asked_for(const char *ref)
{
    size_t i;

    for (i = 0; i < ASKED_MAX; i++) {
        if (D.asked[i].ref[0] != '\0' && strcmp(D.asked[i].ref, ref) == 0) {
            return &D.asked[i].amount;
        }
    }
    return NULL;
}

static void note_asked(const char *ref, uint64_t amount)
{
    if (asked_for(ref) == NULL) {
        snprintf(D.asked[D.asked_next].ref, sizeof D.asked[0].ref, "%s", ref);
        D.asked[D.asked_next].amount = amount;
        D.asked_next = (D.asked_next + 1u) % ASKED_MAX;
    }
}

static bool sale_is_open(void)
{
    return D.sale.state == SB_SALE_REQUESTING || D.sale.state == SB_SALE_SHOWING ||
           D.sale.state == SB_SALE_CHECKING;
}

/* ---- the sale machine's callbacks ------------------------------------ */

static bool sale_random(void *ctx, uint8_t *out, size_t len)
{
    size_t i;

    (void)ctx;
    if (D.h.fail_random) {
        return false;
    }
    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)h_next_rand(&D.h);
    }
    return true;
}

static bool sale_create(void *ctx, const char *ref, sb_paise_t amount)
{
    const uint64_t *before = asked_for(ref);

    (void)ctx;
    FZ_CHECK(before == NULL || *before == amount, "one reference, two amounts");
    return sb_link_send_sale_create(&D.h.link, ref, amount);
}

static bool sale_cancel(void *ctx, const char *id)
{
    (void)ctx;
    return sb_link_send_sale_cancel(&D.h.link, id);
}

static void sale_menu(void *ctx)
{
    (void)ctx;
    sb_menu_open(&D.menu, D.h.now);
}

static bool msg_is(sb_link_msg_type_t type)
{
    return D.delivering && D.msg.type == type;
}

/* Is this change of the screen one the documents allow, for this reason? */
static void check_transition(sb_sale_state_t from, sb_sale_state_t to)
{
    bool ok = false;

    switch (to) {
    case SB_SALE_IDLE:
        ok = (from == SB_SALE_PAID || from == SB_SALE_CLOSED || from == SB_SALE_ERROR) &&
             (D.cause == IN_KEY || (D.cause == IN_TICK && from != SB_SALE_ERROR));
        break;
    case SB_SALE_REQUESTING: ok = from == SB_SALE_IDLE && D.cause == IN_KEY; break;
    case SB_SALE_SHOWING: ok = msg_is(SB_LINK_MSG_SALE_QR) || msg_is(SB_LINK_MSG_READY); break;
    case SB_SALE_CHECKING:
        ok = (D.cause == IN_TICK && from == SB_SALE_SHOWING) || msg_is(SB_LINK_MSG_SALE_QR) ||
             msg_is(SB_LINK_MSG_READY);
        break;
    case SB_SALE_PAID:
        ok = msg_is(SB_LINK_MSG_SALE_PAID) && strcmp(D.msg.u.sale_paid.ref, D.sale.ref) == 0;
        break;
    case SB_SALE_CLOSED:
        ok = (msg_is(SB_LINK_MSG_SALE_CLOSED) &&
              strcmp(D.msg.u.sale_closed.sale, D.sale.sale_id) == 0) ||
             (msg_is(SB_LINK_MSG_READY) &&
              (!D.msg.u.ready.has_sale || strcmp(D.msg.u.ready.sale.ref, D.sale.ref) != 0));
        break;
    case SB_SALE_ERROR:
        ok = D.delivering || (D.cause == IN_KEY && D.h.fail_random) ||
             (D.cause == IN_TICK && from == SB_SALE_REQUESTING);
        break;
    default: break;
    }
    FZ_CHECK(ok, "the screen went from \"%s\" to \"%s\" for no good reason",
             sb_sale_state_text(from), sb_sale_state_text(to));
}

static void check_view(const sb_sale_view_t *v)
{
    char text[SB_AMOUNT_FORMAT_SIZE];

    FZ_CHECK(fz_strnlen(v->entry, sizeof v->entry) < sizeof v->entry &&
                 fz_strnlen(v->amount_text, sizeof v->amount_text) < sizeof v->amount_text &&
                 fz_strnlen(v->notice_amount_text, sizeof v->notice_amount_text) <
                     sizeof v->notice_amount_text,
             "a text on the screen has no end");
    if (v->state != SB_SALE_IDLE) {
        const uint64_t *asked = asked_for(D.sale.ref);

        (void)sb_amount_format(v->amount, text, sizeof text);
        FZ_CHECK(strcmp(text, v->amount_text) == 0, "%s is not %s", v->amount_text, text);
        FZ_CHECK(asked == NULL || *asked == v->amount,
                 "the screen shows an amount nobody asked for");
    }
    if (v->state == SB_SALE_SHOWING) {
        FZ_CHECK(v->upi_len > 0u && v->upi_len <= SB_SALE_QR_MAX_DEFAULT &&
                     v->upi_len == strlen(v->upi) && strncmp(v->upi, "upi://", 6) == 0,
                 "a QR of %zu bytes", v->upi_len);
        if (msg_is(SB_LINK_MSG_SALE_QR) || (msg_is(SB_LINK_MSG_READY) && D.msg.u.ready.has_sale)) {
            const sb_link_sale_t *q = D.msg.type == SB_LINK_MSG_READY ? &D.msg.u.ready.sale
                                                                      : &D.msg.u.sale_qr;

            FZ_CHECK(strcmp(q->ref, D.sale.ref) != 0 || q->amount == v->amount,
                     "the QR is for another amount than the screen says (5.3)");
        }
    }
}

static void sale_show(void *ctx, const sb_sale_view_t *v)
{
    static const sb_ui_extra_t extra = { "No link", "Weak source", true, true };
    bool countdown = D.cause == IN_TICK && v->state == D.shown;

    (void)ctx;
    if (v->state != D.shown) {
        fz_say("    screen: \"%s\" -> \"%s\" %s", sb_sale_state_text(D.shown),
               sb_sale_state_text(v->state), v->amount_text);
        check_transition(D.shown, v->state);
        if (v->state == SB_SALE_REQUESTING) {
            note_asked(D.sale.ref, D.sale.amount);
        }
        D.shown = v->state;
    }
    check_view(v);
    if (countdown) {
        return; /* only the seconds changed: not worth a drawing */
    }
    sb_ui_sale(&D.screen, v, &extra);
    FZ_CHECK(D.screen.line_count <= SB_UI_MAX_LINES && D.screen.band_count <= SB_UI_MAX_BANDS &&
                 D.screen.qr_len <= SB_QR_MAX_PAYLOAD,
             "a screen with too much on it");
    FZ_CHECK((D.screen.qr_len > 0u) == (v->state == SB_SALE_SHOWING), "a QR or none?");
}

/* Returns about how long the sound takes, in ms. */
static uint64_t check_clips(const sb_sale_announce_t *what)
{
    sb_clip_id_t clip[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 99;
    size_t i;

    FZ_CHECK(sb_sale_announce_clips(what, clip, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) &&
                 n <= SB_VOICE_ANNOUNCE_MAX_CLIPS && (n > 0u) == what->voice,
             "no clips for an announcement");
    for (i = 0; i < n; i++) {
        FZ_CHECK(sb_voice_clip_find(clip[i]) != NULL, "clip %u does not exist",
                 (unsigned)clip[i]);
    }
    return 500u + 350u * (uint64_t)n;
}

static void sale_announce(void *ctx, const sb_sale_announce_t *what)
{
    uint64_t ms = check_clips(what);
    uint64_t n = 0;

    (void)ctx;
    fz_say("    says: \"%s\"%s, %llu paise, voice %d", sb_sale_notice_text(what->kind),
           what->repeat ? " (again)" : "", (unsigned long long)what->amount, (int)what->voice);
    if (what->repeat) {
        FZ_CHECK(D.repeat_key && D.has_last, "a repeat that nobody asked for");
        FZ_CHECK(what->kind == D.last.kind && what->amount == D.last.amount &&
                     what->voice == D.last.voice && what->speak_amount == D.last.speak_amount,
                 "Repeat says something else");
        FZ_CHECK(!sale_is_open() || !what->speak_amount || fz_known("repeat-in-sale"),
                 "\"Payment received\" while the sale on the screen is not paid (5.3)");
        return;
    }
    D.said++;
    FZ_CHECK(D.said == 1u, "announced twice");
    if (msg_is(SB_LINK_MSG_SALE_PAID)) {
        const uint64_t *asked = asked_for(D.msg.u.sale_paid.ref);

        n = D.msg.u.sale_paid.msg;
        FZ_CHECK(what->kind == (D.msg.u.sale_paid.late ? SB_SALE_SAY_LATE_PAYMENT
                                                       : SB_SALE_SAY_PAYMENT),
                 "late or not?");
        FZ_CHECK(what->amount == D.msg.u.sale_paid.amount && what->speak_amount,
                 "another amount is announced");
        FZ_CHECK(asked == NULL || *asked == what->amount,
                 "announced an amount the device did not ask for");
        FZ_CHECK(what->voice == (D.msg.u.sale_paid.age_s <= 600u), "voice at age %u",
                 (unsigned)D.msg.u.sale_paid.age_s);
    } else {
        FZ_CHECK(msg_is(SB_LINK_MSG_ALERT), "an announcement without a message (G1)");
        FZ_CHECK((what->kind == SB_SALE_SAY_ALERT_MISMATCH ||
                  what->kind == SB_SALE_SAY_ALERT_ORPHAN) &&
                     !what->speak_amount,
                 "an alert that sounds like a payment");
        n = D.msg.u.alert.msg;
    }
    if (D.model) {
        srv_out_t *o = &D.out[n - 1u - D.base];

        o->heard++;
        o->sound_end = D.clock + ms;
    }
    FZ_CHECK(what->lang == D.lang, "language %d instead of %d", (int)what->lang, (int)D.lang);
    D.last = *what;
    D.has_last = true;
    sb_menu_close(&D.menu); /* as app.c does */
}

/* ---- the link's callbacks -------------------------------------------- */

static bool link_store(void *ctx, uint64_t msg)
{
    bool ok = h_store(ctx, msg);

    FZ_CHECK(D.has_highest && msg == D.highest, "stores %llu, the highest is %llu",
             (unsigned long long)msg, (unsigned long long)D.highest);
    FZ_CHECK(!D.has_stored || msg >= D.stored, "stored numbers go back: %llu after %llu",
             (unsigned long long)msg, (unsigned long long)D.stored);
    if (ok) {
        D.has_stored = true;
        D.stored = msg;
    }
    return ok;
}

static bool link_send(void *ctx, uint32_t conn, const uint8_t *data, size_t len)
{
    bool ok = h_send_binary(ctx, conn, data, len);
    const h_act_t *a = &D.h.log[D.h.log_len - 1u];

    if (!ok) {
        return false;
    }
    FZ_CHECK(D.h.dev_frames_bad == 0u, "the server refuses a frame of the device");
    FZ_CHECK(D.h.link.state >= SB_LINK_SYNCING, "a frame without a session");
    FZ_CHECK(a->t[0] != '\0', "a frame that is no message: %s", D.h.last_payload);
    if (strcmp(a->t, "ack") == 0) {
        FZ_CHECK(D.has_stored && D.stored >= a->msg, "ack of %llu, which is not stored",
                 (unsigned long long)a->msg);
    } else {
        FZ_CHECK(D.h.link.state == SB_LINK_READY, "\"%s\" before \"ready\"", a->t);
    }
    if (D.model) {
        if (D.from_n == QUEUE_MAX) {
            D.overrun = true;
            return true;
        }
        memcpy(D.to_server[(D.from_first + D.from_n) % QUEUE_MAX], D.h.last_payload,
               D.h.last_payload_len + 1u);
        D.from_n++;
    }
    return true;
}

static void note_seen(uint64_t n)
{
    if (D.seen_n < SEEN_MAX) {
        D.seen[D.seen_n++] = n;
    } else {
        D.seen_all = false;
    }
}

static bool was_seen(uint64_t n)
{
    size_t i;

    for (i = 0; i < D.seen_n; i++) {
        if (D.seen[i] == n) {
            return true;
        }
    }
    return false;
}

static void link_deliver(harness_t *h, const sb_link_msg_t *m)
{
    bool new_pay = false;
    bool on_screen = false;
    bool forbidden = false; /* protocol 5.3: announce nothing */

    FZ_CHECK(D.delivering, "a message out of nowhere: type %d", (int)m->type);
    D.delivered++;
    FZ_CHECK(D.delivered == 1u, "one frame, two messages");
    FZ_CHECK(m->type == D.msg.type, "another message was delivered");
    if (m->type == SB_LINK_MSG_SALE_PAID || m->type == SB_LINK_MSG_ALERT) {
        uint64_t n = m->type == SB_LINK_MSG_ALERT ? m->u.alert.msg : m->u.sale_paid.msg;

        FZ_CHECK(!D.has_highest || n > D.highest, "number %llu again, after %llu",
                 (unsigned long long)n, (unsigned long long)D.highest);
        FZ_CHECK(!D.has_stored || n > D.stored, "a stored number is announced again");
        D.has_highest = true;
        D.highest = n;
        note_seen(n);
        new_pay = m->type == SB_LINK_MSG_SALE_PAID;
    }
    if (m->type == SB_LINK_MSG_READY) {
        D.lang = m->u.ready.cfg.lang;
        if (m->u.ready.has_sale && D.sale.state == SB_SALE_IDLE &&
            sb_amount_is_empty(&D.sale.entry) &&
            strcmp(D.sale.abandoned_ref, m->u.ready.sale.ref) != 0) {
            /* After a restart: what the server says it was asked for. */
            note_asked(m->u.ready.sale.ref, m->u.ready.sale.amount);
        }
    }
    if (new_pay) {
        const uint64_t *asked = asked_for(m->u.sale_paid.ref);

        on_screen = strcmp(D.sale.ref, m->u.sale_paid.ref) == 0 &&
                    (sale_is_open() || D.sale.state == SB_SALE_CLOSED);
        forbidden = (asked != NULL && *asked != m->u.sale_paid.amount) ||
                    (on_screen && D.sale.sale_id[0] != '\0' &&
                     strcmp(D.sale.sale_id, m->u.sale_paid.sale) != 0);
    }
    D.said = 0;
    D.cause = IN_MESSAGE;
    sb_sale_on_message(&D.sale, m, h->now);
    D.cause = AT_REST;
    if (new_pay) { /* G3: a confirmed payment is always announced, unless 5.3 forbids it */
        FZ_CHECK((D.said == 1u) == !forbidden, "a payment was %s",
                 forbidden ? "announced" : "lost");
        FZ_CHECK(!on_screen || forbidden || D.sale.state == SB_SALE_PAID, "paid, but not shown");
    } else {
        FZ_CHECK((D.said == 1u) == (m->type == SB_LINK_MSG_ALERT), "said %u things", D.said);
    }
}

static void link_is_down(harness_t *h)
{
    sb_sale_state_t before = D.sale.state;
    cause_t outer = D.cause;

    if (outer == AT_REST) {
        D.cause = IN_DOWN;
    }
    sb_sale_on_link_down(&D.sale, h->now);
    D.cause = outer;
    FZ_CHECK(D.sale.state == before, "a lost connection changed the sale (G6)");
    D.accepted = 0;
    D.proved = false;
    D.to_n = 0; /* what was on its way is lost */
    D.sent = 0;
}

/* ---- power ----------------------------------------------------------- */

static void power_on(void)
{
    static const sb_sale_io_t sale_io = { NULL,      sale_random,   sale_create, sale_cancel,
                                          sale_show, sale_announce, sale_menu };
    uint64_t rng = D.h.rng;
    sb_link_io_t io;
    sb_link_config_t cfg;
    size_t i;

    for (i = 0; i < D.out_n; i++) {
        srv_out_t *o = &D.out[i];

        if (o->sound_end > D.clock) { /* nobody has heard it to its end */
            o->sound_end = 0;
            o->heard--;
            o->cut++;
        }
    }
    for (i = 0; i < D.out_n; i++) {
        uint64_t n = D.base + 1u + i;

        /* Announced, not stored: G2 cannot be kept through a power cut here. */
        if (D.has_highest && n <= D.highest && (!D.has_stored || n > D.stored)) {
            D.out[i].excused++;
        }
    }
    FZ_CHECK(h_init_with(&D.h, D.has_stored, D.stored), "sb_link_init");
    D.h.rng = rng;
    D.h.user = &D;
    D.h.on_deliver = link_deliver;
    D.h.on_down = link_is_down;
    io = h_io(&D.h);
    io.send_binary = link_send;
    io.store_last_msg = link_store;
    cfg.device_id = PV_DEVICE_ID;
    cfg.fw_version = "0.1.0-fuzz";
    cfg.has_last_msg = D.has_stored;
    cfg.last_msg = D.stored;
    FZ_CHECK(sb_link_init(&D.h.link, &io, &cfg), "sb_link_init");

    D.has_highest = D.has_stored;
    D.highest = D.stored;
    D.accepted = 0;
    D.proved = false;
    D.foreign = false;
    D.lang = SB_LANG_MODE_EN;
    memset(D.asked, 0, sizeof D.asked);
    D.asked_next = 0;
    D.cause = AT_REST;
    D.delivering = false;
    D.has_last = false;
    D.shown = SB_SALE_IDLE;
    D.to_n = 0;
    D.sent = 0;
    D.overrun = false;
    sb_menu_init(&D.menu, 80, 0);
    FZ_CHECK(sb_sale_init(&D.sale, &sale_io, 0), "sb_sale_init");
    sb_link_start(&D.h.link, D.h.now);
}

/* ---- checks between steps -------------------------------------------- */

static bool all_zero(const uint8_t *p, size_t n)
{
    uint8_t any = 0;

    while (n-- > 0u) {
        any = (uint8_t)(any | *p++);
    }
    return any == 0u;
}

static void check_device(void)
{
    const sb_link_t *l = &D.h.link;

    FZ_CHECK((unsigned)l->state <= (unsigned)SB_LINK_READY &&
                 (unsigned)D.sale.state <= (unsigned)SB_SALE_ERROR,
             "a state that does not exist");
    FZ_CHECK(l->state >= SB_LINK_SYNCING || all_zero(l->k_s, sizeof l->k_s),
             "the session key outlives the session");
    FZ_CHECK(l->state == SB_LINK_WELCOME || all_zero(l->hs_ctx, sizeof l->hs_ctx),
             "the handshake outlives the handshake");
    FZ_CHECK(l->state < SB_LINK_SYNCING || D.proved,
             "a session with a server that proved nothing");
    FZ_CHECK(l->rx_seq == D.accepted, "%llu frames counted, %llu accepted",
             (unsigned long long)l->rx_seq, (unsigned long long)D.accepted);
    FZ_CHECK(l->has_handled == D.has_highest && (!D.has_highest || l->handled_msg == D.highest),
             "the highest number is wrong");
    FZ_CHECK(D.sale.online == (l->state == SB_LINK_READY), "online, or not?");
    FZ_CHECK(D.shown == D.sale.state, "the screen shows an old state");
    FZ_CHECK(D.h.dev_frames_bad == 0u, "a bad frame from the device");
    FZ_CHECK(sb_sale_view(&D.sale)->online == D.sale.online, "the screen is wrong about the link");
}

/* ---- steps ----------------------------------------------------------- */

/* Time passes, in ticks of at most 250 ms (sb_sale.h, sb_link.h). */
static void pass(uint64_t ms, bool pong)
{
    uint64_t end = D.h.now + ms;

    fz_say("  %llu ms pass", (unsigned long long)ms);
    while (D.h.now < end) {
        uint64_t step = end - D.h.now < 250u ? end - D.h.now : 250u;
        unsigned pings = D.h.pings;

        D.h.now += step;
        D.clock += step;
        D.cause = IN_TICK;
        sb_link_tick(&D.h.link, D.h.now);
        sb_sale_tick(&D.sale, D.h.now);
        D.cause = AT_REST;
        (void)sb_menu_tick(&D.menu, D.h.now);
        if (pong && D.h.pings != pings) {
            sb_link_on_pong(&D.h.link, D.h.link.conn, D.h.now);
        }
    }
}

static void press(sb_key_t key)
{
    fz_say("  key %d", (int)key);
    D.cause = IN_KEY;
    D.said = 0;
    D.repeat_key = key == SB_KEY_REPEAT;
    if (sb_menu_is_open(&D.menu)) {
        (void)sb_menu_on_key(&D.menu, key, D.h.now);
    } else {
        sb_sale_on_key(&D.sale, key, D.h.now);
    }
    D.repeat_key = false;
    D.cause = AT_REST;
    FZ_CHECK(D.said == 0u, "a key made an announcement");
}

/* The shopkeeper types whole rupees, two digits, and Enter. */
static void ask(uint32_t rupees)
{
    bool fresh = !sale_is_open() && sb_amount_is_empty(&D.sale.entry) &&
                 !sb_menu_is_open(&D.menu);

    press((sb_key_t)(SB_KEY_0 + rupees / 10u));
    press((sb_key_t)(SB_KEY_0 + rupees % 10u));
    press(SB_KEY_ENTER);
    if (fresh && D.sale.state == SB_SALE_REQUESTING) {
        FZ_CHECK(D.sale.amount == rupees * 100u || fz_known("first-digit"),
                 "%u rupees typed, %llu paise asked for", (unsigned)rupees,
                 (unsigned long long)D.sale.amount);
    }
}

/* Hand the device a binary frame, and know beforehand what must happen. */
static void feed(const uint8_t *frame, size_t len)
{
    static uint8_t mine[32u + 8192u];
    harness_t *h = &D.h;
    sb_link_state_t state = h->link.state;
    bool faults = h->fail_hmac_key || h->fail_send_binary || h->fail_random;
    bool size_ok = len >= SB_LINK_MIN_FRAME && len <= SB_LINK_MAX_FRAME;
    bool authentic = false;
    bool silent = false; /* a payment with a low number the device never handled */
    int kind = -1;
    uint16_t want = 0; /* the close code */
    unsigned closes = h->closes;
    size_t acks = h->acks_len;
    uint8_t *exact;

    if (state >= SB_LINK_SYNCING && size_ok && h->srv_has_session) {
        (void)h_srv_seal_with(h->srv_k_s, D.accepted, frame + 32, len - 32u, mine);
        authentic = memcmp(mine, frame, len) == 0;
    }
    if (authentic) {
        kind = sb_link_parse_server_message(frame + 32, len - 32u, &D.msg);
    }
    if (state >= SB_LINK_CHALLENGE && state < SB_LINK_SYNCING) {
        want = SB_LINK_CLOSE_MALFORMED; /* section 3: no other frame before the handshake */
    } else if (state >= SB_LINK_SYNCING && !size_ok) {
        want = SB_LINK_CLOSE_MALFORMED; /* section 4, rule 1 */
    } else if (state >= SB_LINK_SYNCING && !authentic) {
        want = SB_LINK_CLOSE_BAD_TAG; /* rule 2 */
    } else if (state >= SB_LINK_SYNCING && kind < 0) {
        want = SB_LINK_CLOSE_MALFORMED; /* rule 3 */
    }
    fz_say("  frame of %zu bytes, %s, kind %d: %.*s", len, authentic ? "authentic" : "false",
           kind, len > 32u ? (int)(len - 32u) : 0, len > 32u ? (const char *)frame + 32 : "");
    D.delivering = authentic && kind == 1 && !h->fail_hmac_key;
    D.delivered = 0;
    if (D.delivering &&
        (D.msg.type == SB_LINK_MSG_SALE_PAID || D.msg.type == SB_LINK_MSG_ALERT)) {
        uint64_t n = D.msg.type == SB_LINK_MSG_ALERT ? D.msg.u.alert.msg : D.msg.u.sale_paid.msg;

        if (D.has_highest && n <= D.highest) {
            D.delivering = false; /* section 6: acknowledged again, otherwise ignored */
            silent = D.seen_all && D.msg.type == SB_LINK_MSG_SALE_PAID && !was_seen(n);
        }
    }
    if (authentic && !h->fail_hmac_key) {
        D.accepted++; /* taken back by link_is_down if the connection ends */
    }
    exact = fz_exact(frame, len);
    sb_link_on_binary(&h->link, h->link.conn, exact, len, h->now);
    free(exact);
    FZ_CHECK(!D.delivering || D.delivered == 1u, "an authentic message was not delivered");
    D.delivering = false;
    FZ_CHECK(!silent || h->acks_len == acks || fz_known("low-number"),
             "payment %llu is acknowledged, but it was never announced (G3)",
             (unsigned long long)D.msg.u.sale_paid.msg);
    if (want != 0u && !faults) {
        FZ_CHECK(h->closes == closes + 1u && h->last_close_code == want &&
                     h->link.state == SB_LINK_WAITING,
                 "close code %u, not %u", (unsigned)h->last_close_code, (unsigned)want);
    } else if (!faults) {
        FZ_CHECK(h->closes == closes, "closed a good connection with %u",
                 (unsigned)h->last_close_code);
    }
}

/* The next step of a proper connection. */
static void connect_step(void)
{
    harness_t *h = &D.h;

    switch (h->link.state) {
    case SB_LINK_STOPPED: sb_link_start(&h->link, h->now); break;
    case SB_LINK_WAITING:
        pass(h->link.deadline > h->now ? h->link.deadline - h->now : 1u, true);
        break;
    case SB_LINK_CONNECTING:
        D.foreign = false;
        h_open(h);
        break;
    case SB_LINK_CHALLENGE: h_challenge(h); break;
    case SB_LINK_WELCOME:
        if (D.foreign) { /* this server did not send that challenge */
            sb_link_on_closed(&h->link, h->link.conn, 4401, h->now);
            break;
        }
        FZ_CHECK(h_srv_take_hello(h), "a bad \"hello\": %s", h->last_text);
        D.proved = true;
        h_welcome(h);
        FZ_CHECK(h->link.state == SB_LINK_SYNCING, "the right server was refused");
        break;
    case SB_LINK_SYNCING:
    case SB_LINK_READY:
    default: break;
    }
    fz_say("  connect: link state %d", (int)h->link.state);
}

static void send_sealed(const char *json, size_t len)
{
    static uint8_t frame[32u + 8192u];

    if (D.h.srv_has_session && len <= 8192u) {
        feed(frame, h_srv_seal_with(D.h.srv_k_s, D.accepted, json, len, frame));
    }
}

/* ======================================================================= */
/* target "link": a hostile network                                        */
/* ======================================================================= */

/* A message with the fields of the moment: the sale on the screen or another
 * one, its amount or another one, the next number or an old one. */
static size_t compose(fz_in_t *in, char *out, size_t cap)
{
    static const uint32_t ttls[] = { 0, 1, 2, 300, 4294967295u };
    static const char *const codes[] = { "amount", "busy", "gateway", "disabled", "rate" };
    static const char *const reasons[] = { "expired", "cancelled", "failed" };
    static const char *const langs[] = { "en", "hi", "en+hi" };
    const char *ref = D.sale.ref;
    const char *id = D.sale.sale_id;
    const uint64_t *asked;
    uint64_t amount;
    uint64_t msg = D.has_highest ? D.highest : 0u;
    char sale[900];
    unsigned ttl;
    int n;

    if (ref[0] == '\0' || fz_chance(in, 25)) {
        ref = D.asked[0].ref[0] != '\0' && fz_chance(in, 50) ? D.asked[0].ref
                                                             : "00112233aabbccdd";
    }
    if (id[0] == '\0' || fz_chance(in, 25)) {
        id = fz_chance(in, 80) ? "s_01JG" : "s_02";
    }
    ttl = ttls[fz_below(in, 5)];
    asked = asked_for(ref);
    amount = asked != NULL && fz_chance(in, 85) ? *asked : 100u + fz_below(in, 3);
    msg = fz_chance(in, 70) ? msg + 1u : (fz_chance(in, 70) ? msg : fz_below(in, 20));
    snprintf(sale, sizeof sale,
             "\"sale\":\"%s\",\"ref\":\"%s\",\"amount\":%llu,\"upi\":\"upi://pay?pa=a@b&tr=%s\","
             "\"ttl\":%u",
             id, ref, (unsigned long long)amount, id, ttl);
    switch (fz_below(in, 8)) {
    case 0:
        n = snprintf(out, cap,
                     "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Shop\","
                     "\"min\":100,\"max\":%u,\"ttl\":300,\"lang\":\"%s\"},\"sale\":%s%s%s}",
                     fz_chance(in, 80) ? 10000000u : 100u, langs[fz_below(in, 3)],
                     ttl == 0u ? "null" : "{", ttl == 0u ? "" : sale, ttl == 0u ? "" : "}");
        break;
    case 1:
    case 2: n = snprintf(out, cap, "{\"t\":\"sale.qr\",%s}", sale); break;
    case 3:
        n = snprintf(out, cap, "{\"t\":\"sale.rejected\",\"ref\":\"%s\",\"code\":\"%s\"}", ref,
                     codes[fz_below(in, 5)]);
        break;
    case 4:
        n = snprintf(out, cap, "{\"t\":\"sale.closed\",\"sale\":\"%s\",\"reason\":\"%s\"}", id,
                     reasons[fz_below(in, 3)]);
        break;
    case 5:
        n = snprintf(out, cap, "{\"t\":\"alert\",\"msg\":%llu,\"code\":\"%s\",\"amount\":%llu}",
                     (unsigned long long)msg, ttl == 0u ? "orphan" : "mismatch",
                     (unsigned long long)amount);
        break;
    case 6:
        n = snprintf(out, cap, "%s", MSG_SERVER[fz_below(in, (uint32_t)MSG_SERVER_COUNT)]);
        break;
    default:
        n = snprintf(out, cap,
                     "{\"t\":\"sale.paid\",\"msg\":%llu,\"sale\":\"%s\",\"ref\":\"%s\","
                     "\"amount\":%llu,\"late\":%s,\"age\":%u}",
                     (unsigned long long)msg, id, ref, (unsigned long long)amount,
                     fz_chance(in, 30) ? "true" : "false", 595u + fz_below(in, 10));
        break;
    }
    return n > 0 && (size_t)n < cap ? (size_t)n : 0u;
}

static void send_composed(fz_in_t *in, bool change)
{
    static char json[4200];
    static uint8_t frame[32u + sizeof json];
    size_t n = compose(in, json, JSON_MAX);

    if (change) {
        fz_rng_t r = fz_fork(in);

        n = fz_mutate(&r, (uint8_t *)json, n, sizeof json, FZ_JSON);
    }
    if (D.h.srv_has_session) {
        n = h_srv_seal_with(D.h.srv_k_s, D.accepted, json, n, frame);
        if (n <= FRAME_MAX) {
            memcpy(D.old[D.old_next], frame, n);
            D.old_len[D.old_next] = n;
            D.old_next = (D.old_next + 1u) % OLD_FRAMES;
        }
        feed(frame, n);
    }
}

/* A frame that somebody on the way has touched, or made. */
static void send_false(fz_in_t *in)
{
    static uint8_t frame[FRAME_MAX];
    static char json[JSON_MAX];
    size_t n = compose(in, json, sizeof json);
    size_t i;

    if (!D.h.srv_has_session || n == 0u) {
        return;
    }
    n = h_srv_seal_with(D.h.srv_k_s, D.accepted, json, n, frame);
    switch (fz_below(in, 8)) {
    case 0: frame[fz_below(in, 32)] ^= (uint8_t)(1u << fz_below(in, 8)); break;
    case 1:
        i = 32u + fz_below(in, (uint32_t)(n - 32u));
        frame[i] ^= (uint8_t)(1u << fz_below(in, 8));
        break;
    case 2: /* the number of another frame */
        n = h_srv_seal_with(D.h.srv_k_s, D.accepted + (fz_chance(in, 50) ? 1u : UINT64_MAX), json,
                            n - 32u, frame);
        break;
    case 3: { /* the device's own direction */
        uint8_t head[9] = { 0x44 };
        test_hmac_t m;

        for (i = 0; i < 8u; i++) {
            head[1u + i] = (uint8_t)(D.accepted >> (56u - 8u * i));
        }
        test_hmac_init(&m, D.h.srv_k_s, 32);
        test_hmac_update(&m, head, sizeof head);
        test_hmac_update(&m, json, n - 32u);
        test_hmac_final(&m, frame);
        break;
    }
    case 4: /* a frame from before */
        i = fz_below(in, OLD_FRAMES);
        n = D.old_len[i];
        memcpy(frame, D.old[i], n);
        break;
    case 5: n = fz_below(in, (uint32_t)n + 1u); break;
    case 6: memcpy(frame, D.h.last_frame, 32); break; /* a tag of the device */
    default: memset(frame, 0, 32); break;
    }
    feed(frame, n);
}

/* An authentic payload of exactly this size. */
static void send_sized(size_t size)
{
    static char json[SB_LINK_MAX_PAYLOAD + 80u];
    static const char start[] = "{\"t\":\"new\",\"p\":\"";

    memset(json, 'x', sizeof json);
    if (size < sizeof start + 2u) {
        memset(json, ' ', sizeof start + 2u);
        memcpy(json, "{}", 2);
    } else {
        memcpy(json, start, sizeof start - 1u);
        memcpy(json + size - 2u, "\"}", 2);
    }
    send_sealed(json, size);
}

static void hostile_text(fz_in_t *in)
{
    static uint8_t text[1600];
    harness_t *h = &D.h;
    sb_link_state_t before = h->link.state;
    uint8_t *exact;
    size_t n;

    if (fz_chance(in, 30)) {
        n = fz_take(in, text, fz_below(in, 200));
    } else {
        /* The proof is one for other nonces, so it is never the right one. */
        n = (size_t)(fz_chance(in, 50)
                         ? snprintf((char *)text, sizeof text,
                                    "{\"t\":\"challenge\",\"ns\":\"%.32s\"}", PV_PROOF_S_HEX)
                         : snprintf((char *)text, sizeof text,
                                    "{\"t\":\"welcome\",\"proof\":\"%.64s\"}", PV_PROOF_S_HEX));
        if (fz_chance(in, 60)) {
            fz_rng_t r = fz_fork(in);

            n = fz_mutate(&r, text, n, sizeof text, FZ_JSON);
        }
    }
    fz_say("  text: %.*s", (int)n, (const char *)text);
    exact = fz_exact(text, n);
    sb_link_on_text(&h->link, h->link.conn, exact, n, h->now);
    free(exact);
    if (before == SB_LINK_CHALLENGE && h->link.state == SB_LINK_WELCOME) {
        D.foreign = true;
    } else if (before >= SB_LINK_CHALLENGE) {
        FZ_CHECK(h->link.state == SB_LINK_WAITING, "a false text was accepted in state %d",
                 (int)before);
        FZ_CHECK(before < SB_LINK_SYNCING || h->last_close_code == 4400u, "close code %u",
                 (unsigned)h->last_close_code);
    }
}

static void app_sends(fz_in_t *in)
{
    static const char *const strings[] = { "", "1.2.3", "s_01JG", "\xE2\x82\xB9", "\xC0\x80",
                                           "\"\\\b\x1f",
                                           "0123456789012345678901234567890123456789",
                                           "01234567890123456789012345678901234567890" };
    static char big[200];
    sb_link_status_t st = { 5, -61, 1000, SB_LINK_POWER_1500, SB_LINK_RESET_PANIC, "v" };
    const char *a = strings[fz_below(in, 8)];
    bool ready = D.h.link.state == SB_LINK_READY;
    unsigned before = D.h.binaries;
    bool sent = false;

    if (fz_chance(in, 40)) {
        size_t n = fz_take(in, big, fz_below(in, 150));

        big[n] = '\0';
        a = big;
    }
    switch (fz_below(in, 4)) {
    case 0:
        sent = sb_link_send_sale_create(&D.h.link, fz_chance(in, 80) ? "0011223344556677" : a,
                                        fz_chance(in, 50) ? 100u : fz_u64(in));
        break;
    case 1: sent = sb_link_send_sale_cancel(&D.h.link, a); break;
    case 2:
        st.voice = a;
        st.up_s = fz_u32(in);
        st.rssi_dbm = (int32_t)fz_u32(in);
        st.power = (sb_link_power_t)fz_below(in, 5);
        st.reset = (sb_link_reset_t)fz_below(in, 8);
        sent = sb_link_send_status(&D.h.link, &st);
        break;
    default: sent = sb_link_send_ota_result(&D.h.link, a, fz_chance(in, 50), a); break;
    }
    FZ_CHECK(!sent || ready, "sent without a link");
    FZ_CHECK(!sent || D.h.binaries == before + 1u, "sent nothing");
}

/* Events of a connection that is gone, or never was. */
static void stale_events(uint32_t conn)
{
    sb_link_t *l = &D.h.link;
    sb_link_state_t before = l->state;

    sb_link_on_open(l, conn, true, D.h.now);
    sb_link_on_text(l, conn, (const uint8_t *)"{}", 2, D.h.now);
    sb_link_on_binary(l, conn, D.h.last_frame, 40, D.h.now);
    sb_link_on_pong(l, conn, D.h.now);
    sb_link_on_closed(l, conn, 4401, D.h.now);
    FZ_CHECK(l->state == before, "an event of another connection counted");
}

static void hostile_step(fz_in_t *in)
{
    static const uint16_t codes[] = { 1000, 1006, 1012, 4401, 4409, 4429, 0, 65535 };
    static const uint16_t sizes[] = { 0, 1, 2, 3, 4, 40, 4094, 4095, 4096, 4097, 4098, 4100 };
    static uint8_t raw[300];
    harness_t *h = &D.h;
    uint8_t f;
    size_t n;

    switch (fz_below(in, 24)) {
    case 0:
    case 1:
    case 2:
    case 3: connect_step(); break;
    case 4:
    case 5:
    case 6:
    case 7: send_composed(in, false); break;
    case 8:
    case 9:
    case 10: send_composed(in, true); break;
    case 11: send_false(in); break;
    case 12: hostile_text(in); break;
    case 13:
        n = fz_take(in, raw, fz_below(in, 256));
        feed(raw, n);
        break;
    case 14: pass((uint64_t)fz_u8(in) * 40u, fz_chance(in, 80)); break;
    case 15: pass((uint64_t)fz_u8(in) * 1300u, fz_chance(in, 80)); break;
    case 16: press((sb_key_t)fz_below(in, SB_KEY_COUNT + 1u)); break;
    case 17: ask(10u + fz_below(in, 90)); break;
    case 18: app_sends(in); break;
    case 19: sb_link_on_closed(&h->link, h->link.conn, codes[fz_below(in, 8)], h->now); break;
    case 20: stale_events(h->link.conn + (fz_chance(in, 50) ? 1u : UINT32_MAX)); break;
    case 21:
        f = fz_u8(in);
        h->fail_store = (f & 3u) == 1u;
        h->fail_send_binary = (f & 12u) == 4u;
        h->fail_random = (f & 48u) == 16u;
        h->fail_hmac_key = (f & 192u) == 64u;
        break;
    case 22:
        if (fz_chance(in, 50)) {
            power_on();
        } else {
            sb_link_stop(&h->link);
            link_is_down(h); /* app.c: link_down() */
        }
        break;
    default: send_sized(sizes[fz_below(in, 12)]); break;
    }
}

/* ======================================================================= */
/* target "sale": a server that behaves, and bad luck                      */
/* ======================================================================= */

static void drop(uint16_t code)
{
    fz_say("  the connection drops");
    sb_link_on_closed(&D.h.link, D.h.link.conn, code, D.h.now);
}

static void srv_push(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void srv_push(const char *fmt, ...)
{
    va_list ap;

    if (!D.h.srv_has_session) {
        return;
    }
    if (D.to_n == QUEUE_MAX) { /* nobody reads: the server gives up */
        drop(1006);
        return;
    }
    va_start(ap, fmt);
    vsnprintf(D.to_device[(D.to_first + D.to_n) % QUEUE_MAX], JSON_MAX, fmt, ap);
    va_end(ap);
    D.to_n++;
}

static unsigned srv_ttl(const srv_sale_t *s)
{
    return s->ends > D.clock ? (unsigned)((s->ends - D.clock) / 1000u) : 0u;
}

static void srv_push_qr(const srv_sale_t *s)
{
    srv_push("{\"t\":\"sale.qr\",\"ref\":\"%s\",\"sale\":\"%s\",\"amount\":%llu,\"upi\":\"%s\","
             "\"ttl\":%u}",
             s->ref, s->id, (unsigned long long)s->amount, s->upi, srv_ttl(s));
}

static void srv_push_closed(const srv_sale_t *s)
{
    srv_push("{\"t\":\"sale.closed\",\"sale\":\"%s\",\"reason\":\"%s\"}", s->id,
             s->state == EXPIRED ? "expired" : "cancelled");
}

static void srv_push_out(uint64_t n)
{
    const srv_out_t *o = &D.out[n - 1u - D.base];

    if (o->paid) {
        const srv_sale_t *s = &D.sales[o->sale];

        srv_push("{\"t\":\"sale.paid\",\"msg\":%llu,\"sale\":\"%s\",\"ref\":\"%s\","
                 "\"amount\":%llu,\"late\":%s,\"age\":%llu,\"payer\":\"ra***@bank\"}",
                 (unsigned long long)n, s->id, s->ref, (unsigned long long)s->amount,
                 o->late ? "true" : "false", (unsigned long long)((D.clock - o->born) / 1000u));
    } else {
        srv_push("{\"t\":\"alert\",\"msg\":%llu,\"code\":\"%s\",\"amount\":%llu}",
                 (unsigned long long)n, o->sale >= 0 ? "mismatch" : "orphan",
                 (unsigned long long)o->amount);
    }
}

/* Every reliable message that this connection has not carried yet. */
static void srv_flush(void)
{
    uint64_t n = D.sent > D.base ? D.sent + 1u : D.base + 1u;

    for (; D.h.srv_has_session && n <= D.base + D.out_n; n++) {
        if (!D.out[n - 1u - D.base].acked) {
            srv_push_out(n);
        }
        D.sent = n;
    }
}

static srv_sale_t *srv_open(void)
{
    size_t i;

    for (i = 0; i < D.sales_n; i++) {
        if (D.sales[i].state == OPEN) {
            return &D.sales[i];
        }
    }
    return NULL;
}

static void srv_start_session(void)
{
    const srv_sale_t *s = srv_open();
    char sale[400] = "null";

    if (s != NULL) {
        snprintf(sale, sizeof sale,
                 "{\"ref\":\"%s\",\"sale\":\"%s\",\"amount\":%llu,\"upi\":\"%s\",\"ttl\":%u}",
                 s->ref, s->id, (unsigned long long)s->amount, s->upi, srv_ttl(s));
    }
    D.sent = 0;
    D.from_n = 0;
    srv_flush();
    srv_push("{\"t\":\"ready\",\"time\":%llu,\"cfg\":{\"payee\":\"Test Shop\",\"min\":100,"
             "\"max\":10000000,\"ttl\":300,\"lang\":\"en+hi\"},\"sale\":%s}",
             (unsigned long long)(1798156800u + D.clock / 1000u), sale);
}

static srv_out_t *srv_new_out(void)
{
    srv_out_t *o = &D.out[D.out_n];

    if (D.out_n == OUT_MAX) {
        return NULL;
    }
    D.out_n++;
    memset(o, 0, sizeof *o);
    o->born = D.clock;
    o->sale = -1;
    o->amount = 5000;
    return o;
}

static void srv_pay(size_t i, uint64_t amount)
{
    srv_sale_t *s = &D.sales[i];
    srv_out_t *o = srv_new_out();

    if (o == NULL) {
        return;
    }
    o->sale = (int)i;
    o->amount = amount;
    o->paid = amount == s->amount;
    o->late = s->state != OPEN;
    if (o->paid) {
        s->state = PAID;
    }
    fz_say("  the customer pays %llu paise for %s", (unsigned long long)amount, s->id);
    srv_flush();
}

/* service.py: _answer_existing and _open_new_sale. */
static void srv_create(const char *ref, uint64_t amount)
{
    srv_sale_t *s;
    size_t i;
    uint64_t n;

    FZ_CHECK(strlen(ref) == 16u, "a reference of %zu characters", strlen(ref));
    for (i = 0; i < D.sales_n; i++) { /* the same reference never makes a second sale */
        s = &D.sales[i];
        if (strcmp(s->ref, ref) != 0) {
            continue;
        }
        FZ_CHECK(s->amount == amount, "the same reference, another amount");
        if (s->state == OPEN) {
            srv_push_qr(s);
        } else if (s->state == PAID) {
            for (n = D.base + 1u; n <= D.sent; n++) {
                if (D.out[n - 1u - D.base].paid && D.out[n - 1u - D.base].sale == (int)i) {
                    srv_push_out(n);
                }
            }
        } else {
            srv_push_closed(s);
        }
        return;
    }
    if (amount < 100u || amount > 10000000u || D.sales_n == SALES_MAX) {
        srv_push("{\"t\":\"sale.rejected\",\"ref\":\"%s\",\"code\":\"%s\"}", ref,
                 D.sales_n == SALES_MAX ? "rate" : "amount");
        return;
    }
    s = srv_open();
    if (s != NULL) { /* one open sale per device */
        s->state = CANCELLED;
        srv_push_closed(s);
    }
    s = &D.sales[D.sales_n++];
    memset(s, 0, sizeof *s);
    snprintf(s->id, sizeof s->id, "s_%03u", (unsigned)D.sales_n);
    memcpy(s->ref, ref, sizeof s->ref);
    snprintf(s->upi, sizeof s->upi, "upi://pay?pa=shop@bank&tr=s_%03u", (unsigned)D.sales_n);
    s->amount = amount;
    s->ends = D.clock + 300000u;
    srv_push_qr(s);
}

static void srv_cancel(const char *id)
{
    size_t i;

    for (i = 0; i < D.sales_n; i++) {
        srv_sale_t *s = &D.sales[i];

        if (strcmp(s->id, id) == 0) {
            s->state = s->state == OPEN ? CANCELLED : s->state;
            if (s->state != PAID) {
                srv_push_closed(s);
            }
        }
    }
}

/* The server reads the oldest frame of the device. */
static void srv_read(void)
{
    const char *json = D.to_server[D.from_first];
    sb_json_val_t root, v;
    char t[16] = "";
    char text[200] = "";
    uint64_t n = 0;

    if (D.from_n == 0u) {
        return;
    }
    D.from_first = (D.from_first + 1u) % QUEUE_MAX;
    D.from_n--;
    fz_say("  the server reads %s", json);
    FZ_CHECK(sb_json_parse_object((const uint8_t *)json, strlen(json), &root) &&
                 sb_json_object_get(root, "t", &v) &&
                 sb_json_get_string(v, t, sizeof t, NULL, NULL),
             "the device sends nonsense");
    if (strcmp(t, "ack") == 0) {
        FZ_CHECK(sb_json_object_get(root, "msg", &v) && sb_json_get_uint(v, UINT64_MAX, &n),
                 "ack without a number");
        if (n > D.base && n <= D.base + D.out_n) {
            D.out[n - 1u - D.base].acked = true;
        }
    } else if (strcmp(t, "sale.create") == 0) {
        FZ_CHECK(sb_json_object_get(root, "ref", &v) &&
                     sb_json_get_string(v, text, sizeof text, NULL, NULL) &&
                     sb_json_object_get(root, "amount", &v) &&
                     sb_json_get_uint(v, UINT64_MAX, &n),
                 "sale.create");
        srv_create(text, n);
    } else if (strcmp(t, "sale.cancel") == 0) {
        FZ_CHECK(sb_json_object_get(root, "sale", &v) &&
                     sb_json_get_string(v, text, sizeof text, NULL, NULL),
                 "sale.cancel");
        srv_cancel(text);
    }
}

/* The device reads the oldest frame of the server. */
static void dev_read(void)
{
    static char json[JSON_MAX];

    if (D.to_n == 0u || D.h.link.state < SB_LINK_SYNCING) {
        return;
    }
    memcpy(json, D.to_device[D.to_first], JSON_MAX);
    D.to_first = (D.to_first + 1u) % QUEUE_MAX;
    D.to_n--;
    send_sealed(json, strlen(json));
}

static void srv_expire(void)
{
    srv_sale_t *s = srv_open();

    if (s != NULL && s->ends <= D.clock) {
        fz_say("  %s expires", s->id);
        s->state = EXPIRED;
        srv_push_closed(s);
    }
}

static void good_connect_step(void)
{
    bool had = D.h.link.state >= SB_LINK_SYNCING;

    connect_step();
    if (!had && D.h.link.state >= SB_LINK_SYNCING) {
        srv_start_session();
    }
}

static void good_step(fz_in_t *in)
{
    harness_t *h = &D.h;
    const srv_sale_t *s;
    uint8_t f;
    size_t i;

    if (D.overrun) {
        D.overrun = false;
        drop(1006);
    }
    switch (fz_below(in, 22)) {
    case 0:
    case 1:
    case 2: good_connect_step(); break;
    case 3:
    case 4:
    case 5: dev_read(); break;
    case 6:
    case 7: srv_read(); break;
    case 8:
    case 9: ask(10u + fz_below(in, 90)); break;
    case 10: press((sb_key_t)fz_below(in, SB_KEY_COUNT)); break;
    case 11: press(fz_chance(in, 50) ? SB_KEY_CANCEL : SB_KEY_REPEAT); break;
    case 12: pass((uint64_t)fz_u8(in) * 40u, true); break;
    case 13: pass((uint64_t)fz_u8(in) * 1300u, fz_chance(in, 90)); break;
    case 14: /* the connection drops; the server may still have read the rest */
        while (D.from_n > 0u && fz_chance(in, 60)) {
            srv_read();
        }
        D.from_n = 0;
        drop(fz_chance(in, 80) ? 1006u : 4409u);
        break;
    case 15:
    case 16: /* the customer: the open sale, or any other */
        if (D.sales_n == 0u) {
            break;
        }
        s = srv_open();
        i = s != NULL && fz_chance(in, 70) ? (size_t)(s - D.sales)
                                           : fz_below(in, (uint32_t)D.sales_n);
        srv_pay(i, D.sales[i].amount + (fz_chance(in, 90) ? 0u : 100u));
        break;
    case 17: /* a payment that belongs to no sale */
        if (srv_new_out() != NULL) {
            srv_flush();
        }
        break;
    case 18: srv_expire(); break;
    case 19:
        fz_say("  power cut");
        D.from_n = 0;
        power_on();
        break;
    case 20:
        f = fz_u8(in);
        h->fail_store = (f & 3u) == 1u;
        h->fail_send_binary = (f & 12u) == 4u;
        h->fail_random = (f & 48u) == 16u;
        fz_say("  faults: store %d, send %d, random %d", (int)h->fail_store,
               (int)h->fail_send_binary, (int)h->fail_random);
        break;
    default: /* the backend answers a repeated request: an old number again */
        if (D.sent > D.base) {
            srv_push_out(D.base + 1u + fz_below(in, (uint32_t)(D.sent - D.base)));
        }
        break;
    }
}

/* Until neither side has anything left to say. */
static void settle(void)
{
    unsigned turns = 0;

    while (D.h.link.state != SB_LINK_READY || D.to_n > 0u || D.from_n > 0u) {
        FZ_CHECK(++turns < 2000u, "the two sides never come to rest (link state %d)",
                 (int)D.h.link.state);
        if (D.h.link.state >= SB_LINK_SYNCING && D.to_n > 0u) {
            dev_read();
        } else if (D.h.link.state >= SB_LINK_SYNCING && D.from_n > 0u) {
            srv_read();
        } else {
            FZ_CHECK(D.h.link.state < SB_LINK_SYNCING, "no \"ready\" (link state %d)",
                     (int)D.h.link.state);
            good_connect_step();
        }
        check_device();
    }
}

static void check_book(void)
{
    const srv_sale_t *s = srv_open();
    size_t i;

    for (i = 0; i < D.out_n; i++) {
        const srv_out_t *o = &D.out[i];

        FZ_CHECK(o->acked, "message %zu is never acknowledged", i + 1u);
        FZ_CHECK(o->heard >= 1u || (o->cut > 0u && fz_known("sound-cut")),
                 "message %zu was never announced to its end (G3)", i + 1u);
        FZ_CHECK(o->heard <= 1u + o->excused, "message %zu was announced %u times (G2)", i + 1u,
                 o->heard);
    }
    if (s != NULL) {
        FZ_CHECK((D.sale.state == SB_SALE_SHOWING || D.sale.state == SB_SALE_CHECKING) &&
                     strcmp(D.sale.sale_id, s->id) == 0,
                 "%s can be paid, but the screen does not show it (\"%s\")", s->id,
                 sb_sale_state_text(D.sale.state));
    }
}

/* Everything works again. Nothing may have been lost, and a new sale works. */
static void good_ending(void)
{
    const srv_sale_t *s;
    size_t i;

    fz_say("-- the end: everything works again");
    D.h.fail_store = false;
    D.h.fail_send_binary = false;
    D.h.fail_random = false;
    D.h.fail_hmac_key = false;
    if (!D.model) { /* the hostile part is over: a server with an empty book */
        D.model = true;
        D.base = D.has_highest ? D.highest : 0u;
    }
    if (D.h.link.state >= SB_LINK_CONNECTING) {
        drop(1006); /* so that everything unacknowledged is sent again */
    }
    D.from_n = 0;
    D.overrun = false;
    settle();
    check_book();
    /* The shopkeeper waits, the server ends what is open. */
    for (i = 0; i < 8u && D.sale.state != SB_SALE_IDLE; i++) {
        bool qr = D.sale.state == SB_SALE_SHOWING || D.sale.state == SB_SALE_CHECKING;

        pass(qr ? 301000u : 5000u, true);
        srv_expire();
        settle();
        sb_menu_close(&D.menu);
        if (D.sale.state == SB_SALE_ERROR) {
            press(SB_KEY_5);
        }
    }
    FZ_CHECK(D.sale.state == SB_SALE_IDLE, "stuck in \"%s\"", sb_sale_state_text(D.sale.state));
    check_book();
    sb_menu_close(&D.menu);
    if (D.sales_n == SALES_MAX || D.out_n == OUT_MAX || D.base > SB_JSON_MAX_UINT - 1000u) {
        return; /* the model is full, or an authentic message used up the numbers */
    }
    press(SB_KEY_CANCEL);
    ask(12);
    FZ_CHECK(D.sale.state == SB_SALE_REQUESTING, "Enter does not start a sale");
    settle();
    s = srv_open();
    FZ_CHECK(s != NULL && s->amount == 1200u && D.sale.state == SB_SALE_SHOWING &&
                 strcmp(sb_sale_view(&D.sale)->upi, s->upi) == 0,
             "the new sale is not on the screen");
    srv_pay((size_t)(s - D.sales), s->amount);
    settle();
    FZ_CHECK(D.sale.state == SB_SALE_PAID && D.out[D.out_n - 1u].heard == 1u &&
                 D.last.amount == 1200u && D.last.kind == SB_SALE_SAY_PAYMENT,
             "the new sale was paid, but the device does not say so");
    pass(5000, true);
    FZ_CHECK(D.sale.state == SB_SALE_IDLE, "the Paid screen does not end");
}

static void start_case(fz_in_t *in, bool model)
{
    memset(&D, 0, sizeof D);
    D.model = model;
    D.clock = 1000;
    D.seen_all = true;
    D.h.rng = fz_u16(in);
    if (!model && fz_chance(in, 30)) { /* a device that has been in use */
        fz_rng_t r = fz_fork(in);

        D.has_stored = true;
        D.stored = fz_edge(&r) & (UINT64_MAX >> 11);
        D.seen_all = false;
    }
    power_on();
}

static void run_link(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };

    start_case(&in, false);
    while (!fz_end(&in)) {
        hostile_step(&in);
        check_device();
    }
    good_ending();
}

static void run_sale(const uint8_t *data, size_t len)
{
    fz_in_t in = { data, len, 0 };

    start_case(&in, true);
    while (!fz_end(&in)) {
        good_step(&in);
        check_device();
    }
    good_ending();
}

/* ---- seeds ----------------------------------------------------------- */

static void seed_link(void)
{
    /* Connect, "ready", a sale, its QR, the payment. */
    static const uint8_t a[] = { 1, 2, 90, 0, 0, 0, 0, 0, 4, 90, 90, 0, 0, 90, 90, 0, 90, 0,
                                 17, 40, 4, 0, 0, 3, 0, 0, 1, 4, 0, 0, 0, 0, 0, 7, 0, 0 };
    static const uint8_t b[] = { 9, 9, 10, 1, 1, 1, 1, 17, 1, 11, 4, 90, 0, 90, 0, 0, 0, 0, 0 };

    fz_seed(a, sizeof a);
    fz_seed(b, sizeof b);
}

static void seed_sale(void)
{
    /* Four steps to connect, read "ready", type and Enter, the server reads the
     * status report and the request, the device reads the QR, the customer
     * pays, the device reads it, the server reads the ack. */
    static const uint8_t a[] = { 1, 2, 0, 0, 0, 0, 3, 8, 3, 6, 6, 3, 15, 0, 0, 3, 6 };
    static const uint8_t b[] = { 1, 2, 0, 0, 0, 0, 3, 8, 3, 6, 6, 3, 14, 99, 0, 15, 0, 0,
                                 0, 0, 0, 0, 3, 3 };
    static const uint8_t c[] = { 1, 2, 0, 0, 0, 0, 3, 8, 3, 6, 6, 3, 13, 255, 0, 18, 3, 12, 90,
                                 15, 0, 0, 3 };

    fz_seed(a, sizeof a);
    fz_seed(b, sizeof b);
    fz_seed(c, sizeof c);
}

/* ---- the table ------------------------------------------------------- */

const fz_target_t fz_link_targets[] = {
    { "link", "the device against a hostile network", FZ_BYTES, 500, seed_link, run_link },
    { "sale", "the device against a good server and bad luck", FZ_BYTES, 300, seed_sale,
      run_sale },
    { NULL, NULL, FZ_BYTES, 0, NULL, NULL }
};
