/*
 * sb_sale.c - the sale state machine. See sb_sale.h for the rules R1 to R4
 * and for the choices made where the documents are silent.
 *
 * Two facts make R2 and R4 easy to check by reading:
 *   - SB_SALE_PAID is assigned in exactly one place, on_paid(), and the two
 *     payment announcements are built in exactly one place, on_paid() too.
 *     The Repeat key announces a copy marked as a repeat, which has other
 *     words and another tone.
 *   - SB_SALE_CLOSED is assigned in exactly one place, enter_closed(), which
 *     is called only for sale.closed and for a "ready" message.
 */
#include "sb_sale.h"

#include <string.h>

static bool streq(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/* Copy a NUL-terminated string that is known to fit (checked at the call). */
static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);

    if (n >= cap) {
        n = cap - 1u;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static bool tracking(const sb_sale_t *s)
{
    return s->ref[0] != '\0';
}

/* ---- words ---------------------------------------------------------- */

const char *sb_sale_state_text(sb_sale_state_t state)
{
    switch (state) {
    case SB_SALE_IDLE: return "Enter amount";
    case SB_SALE_REQUESTING: return "Getting QR...";
    case SB_SALE_SHOWING: return SB_SALE_TEXT_SCAN;
    case SB_SALE_CHECKING: return "Checking payment...";
    case SB_SALE_PAID: return "Paid";
    case SB_SALE_CLOSED: return "Sale ended"; /* the screen uses sb_sale_end_text */
    case SB_SALE_ERROR: return "Error";
    default: return "";
    }
}

const char *sb_sale_error_text(sb_sale_error_t error)
{
    switch (error) {
    case SB_SALE_ERR_UNREACHABLE: return "Server not reachable";
    case SB_SALE_ERR_REJECT_AMOUNT: return "Amount not allowed";
    case SB_SALE_ERR_REJECT_BUSY: return "Server busy, try again";
    case SB_SALE_ERR_REJECT_GATEWAY: return "Payment service not available";
    case SB_SALE_ERR_REJECT_DISABLED: return "Device disabled";
    case SB_SALE_ERR_REJECT_RATE: return "Too many requests, wait";
    case SB_SALE_ERR_AMOUNT_MISMATCH: return "Amount mismatch";
    case SB_SALE_ERR_QR_TOO_LONG: return "QR too long for this screen";
    case SB_SALE_ERR_BAD_REPLY: return "Server answer not understood";
    case SB_SALE_ERR_DEVICE: return "Device error, try again";
    case SB_SALE_ERR_NONE:
    default: return "";
    }
}

const char *sb_sale_end_text(sb_sale_end_t end)
{
    switch (end) {
    case SB_SALE_END_EXPIRED: return "Not paid: expired";
    case SB_SALE_END_CANCELLED: return "Cancelled";
    case SB_SALE_END_FAILED: return "Not paid: failed";
    case SB_SALE_END_UNKNOWN:
    default: return "Not confirmed";
    }
}

const char *sb_sale_hint_text(sb_sale_hint_t hint)
{
    switch (hint) {
    case SB_SALE_HINT_ENTER_AMOUNT: return "Enter an amount";
    case SB_SALE_HINT_TOO_LOW: return "Amount too low";
    case SB_SALE_HINT_TOO_HIGH: return "Amount too high";
    case SB_SALE_HINT_TWO_DECIMALS: return "Two decimals at most";
    case SB_SALE_HINT_NO_RECENT: return "No recent payment";
    case SB_SALE_HINT_NONE:
    default: return "";
    }
}

const char *sb_sale_notice_text(sb_sale_say_t kind)
{
    switch (kind) {
    case SB_SALE_SAY_PAYMENT: return "Payment received";
    case SB_SALE_SAY_LATE_PAYMENT: return "Late payment received";
    case SB_SALE_SAY_ALERT_MISMATCH: return "Amount mismatch, check with customer";
    case SB_SALE_SAY_ALERT_ORPHAN: return "Payment with no sale, check";
    case SB_SALE_SAY_MISMATCH: return "Amount mismatch";
    case SB_SALE_SAY_LAST: return "Last payment";
    case SB_SALE_SAY_NONE:
    default: return "";
    }
}

/* ---- the screen ----------------------------------------------------- */

static uint32_t seconds_left(const sb_sale_t *s, sb_ms_t now)
{
    uint64_t ms;
    uint64_t secs;

    if (s->state != SB_SALE_SHOWING || now >= s->expires_at) {
        return 0;
    }
    ms = s->expires_at - now;
    secs = (ms + 999u) / 1000u; /* round up: "1" is shown until the last moment */
    return secs > UINT32_MAX ? UINT32_MAX : (uint32_t)secs;
}

/* "1 minute ago" */
static void ago(char out[SB_SALE_AGO_SIZE], uint32_t secs)
{
    static const char *const units[] = { " second", " minute", " hour" };
    unsigned u = secs < 60u ? 0u : secs < 3600u ? 1u : 2u;
    uint32_t n = u == 0u ? secs : u == 1u ? secs / 60u : secs / 3600u;
    char digits[11];
    size_t at = sizeof digits - 1u;
    uint32_t left = n;

    digits[at] = '\0';
    do {
        digits[--at] = (char)('0' + left % 10u);
        left /= 10u;
    } while (left > 0u);
    /* The longest is "1193046 hours ago". */
    copy_str(out, SB_SALE_AGO_SIZE, digits + at);
    copy_str(out + strlen(out), SB_SALE_AGO_SIZE - strlen(out), units[u]);
    copy_str(out + strlen(out), SB_SALE_AGO_SIZE - strlen(out), n == 1u ? " ago" : "s ago");
}

static void view_notice(const sb_sale_t *s, sb_sale_view_t *v)
{
    if (s->notice != SB_SALE_SAY_NONE) {
        v->notice = s->notice;
        v->notice_amount = s->notice_amount;
        v->notice_more = s->keep_count;
        if (s->notice == SB_SALE_SAY_LAST) {
            ago(v->notice_ago, s->notice_age_s);
        }
    } else if (s->keep_count > 0u) {
        v->notice = s->keep[0].kind;
        v->notice_amount = s->keep[0].amount;
        v->notice_waits = true;
        v->notice_silent = s->keep[0].silent;
        v->notice_more = (uint8_t)(s->keep_count - 1u);
    } else {
        return;
    }
    (void)sb_amount_format(v->notice_amount, v->notice_amount_text,
                           sizeof v->notice_amount_text);
}

static void flush(sb_sale_t *s, sb_ms_t now)
{
    sb_sale_view_t *v = &s->view;

    if (!s->dirty) {
        return;
    }
    s->dirty = false;
    memset(v, 0, sizeof *v);
    v->state = s->state;
    v->online = s->online;
    v->payee = s->payee;
    v->min = s->entry.min;
    v->max = s->entry.max;
    v->upi = "";
    v->test = s->test;
    view_notice(s, v);
    if (s->state == SB_SALE_IDLE) {
        (void)sb_amount_entry_text(&s->entry, true, v->entry, sizeof v->entry);
        v->hint = s->hint;
    } else {
        v->amount = s->amount;
        (void)sb_amount_format(s->amount, v->amount_text, sizeof v->amount_text);
    }
    if (s->state == SB_SALE_SHOWING) {
        v->upi = s->upi;
        v->upi_len = s->upi_len;
        v->seconds_left = seconds_left(s, now);
        s->shown_seconds = v->seconds_left;
    }
    if (s->state == SB_SALE_SHOWING || s->state == SB_SALE_CHECKING) {
        v->cancelling = s->cancel_wanted;
    }
    if (s->state == SB_SALE_PAID) {
        v->late = s->late;
        v->paid_waits = s->deadline == 0u;
        v->paid_silent = s->paid_silent;
    }
    if (s->state == SB_SALE_CLOSED) {
        v->end = s->end;
    }
    if (s->state == SB_SALE_ERROR) {
        v->error = s->error;
    }
    s->io.show(s->io.ctx, v);
}

static void set_notice(sb_sale_t *s, sb_sale_say_t kind, sb_paise_t amount, uint64_t msg,
                       sb_ms_t now)
{
    s->notice = kind;
    s->notice_amount = amount;
    s->notice_msg = msg;
    s->notice_until = now + SB_SALE_NOTICE_SHOW_MS;
    s->dirty = true;
}

static void report_handled(sb_sale_t *s, uint64_t msg)
{
    if (msg != 0u && s->io.handled != NULL) {
        s->io.handled(s->io.ctx, msg);
    }
}

static void drop_keep(sb_sale_t *s, unsigned i)
{
    s->keep_count--;
    memmove(&s->keep[i], &s->keep[i + 1u], (size_t)(s->keep_count - i) * sizeof s->keep[0]);
}

/* A notice that stays until Enter. msg may be there already (the tone of an
 * old payment failed): then only its mark changes. */
static void add_keep(sb_sale_t *s, sb_sale_say_t kind, sb_paise_t amount, uint64_t msg,
                     bool silent, sb_ms_t now)
{
    unsigned i;

    s->dirty = true;
    for (i = 0; msg != 0u && i < s->keep_count; i++) {
        if (s->keep[i].msg == msg) {
            s->keep[i].silent = silent;
            return;
        }
    }
    if (s->keep_count >= SB_SALE_KEEP_MAX) {
        /* Nobody has pressed Enter for 64 notices. Give up the oldest that
         * the server does not wait for; if there is none, the oldest, which
         * the server then sends again after the next start. */
        for (i = 0; i < s->keep_count && s->keep[i].msg != 0u; i++) {
        }
        drop_keep(s, i < s->keep_count ? i : 0u);
    }
    if (s->keep_count == 0u) {
        s->keep_since = now;
        s->keep_next = false;
    }
    s->keep[s->keep_count].kind = kind;
    s->keep[s->keep_count].amount = amount;
    s->keep[s->keep_count].msg = msg;
    s->keep[s->keep_count].silent = silent;
    s->keep_count++;
}

/* Enter, while a notice waits for it. False: the key is for the screen below. */
static bool confirm_keep(sb_sale_t *s, sb_ms_t now)
{
    uint64_t msg;

    if (s->keep_count == 0u || s->notice != SB_SALE_SAY_NONE) {
        return false;
    }
    if (now < s->keep_since + SB_SALE_SEEN_MS) {
        return s->keep_next; /* a second press for the one before: no effect */
    }
    msg = s->keep[0].msg;
    drop_keep(s, 0);
    s->keep_since = now;
    s->keep_next = true;
    s->dirty = true;
    report_handled(s, msg);
    return true;
}

/* ---- memory of what this device asked for (R1) ---------------------- */

static const sb_sale_past_t *recall(const sb_sale_t *s, const char *ref)
{
    size_t i;

    for (i = 0; i < SB_SALE_HISTORY; i++) {
        if (s->history[i].ref[0] != '\0' && streq(s->history[i].ref, ref)) {
            return &s->history[i];
        }
    }
    return NULL;
}

/* Only for a reference that is not remembered yet: one reference, one amount. */
static void remember(sb_sale_t *s, const char *ref, sb_paise_t amount)
{
    sb_sale_past_t *p = &s->history[s->history_next];

    if (recall(s, ref) != NULL) {
        return;
    }
    copy_str(p->ref, sizeof p->ref, ref);
    p->amount = amount;
    s->history_next = (uint8_t)((s->history_next + 1u) % SB_SALE_HISTORY);
}

/* ---- transitions ---------------------------------------------------- */

static void forget_sale(sb_sale_t *s)
{
    s->ref[0] = '\0';
    s->sale_id[0] = '\0';
    s->upi[0] = '\0';
    s->upi_len = 0;
    s->create_sent = false;
    s->cancel_wanted = false;
    s->cancel_sent = false;
    s->late = false;
}

static void enter_idle(sb_sale_t *s)
{
    forget_sale(s);
    s->state = SB_SALE_IDLE;
    s->hint = SB_SALE_HINT_NONE;
    s->error = SB_SALE_ERR_NONE;
    s->dirty = true;
}

static void enter_error(sb_sale_t *s, sb_sale_error_t why, sb_ms_t now)
{
    s->state = SB_SALE_ERROR;
    s->error = why;
    s->deadline = now + SB_SALE_ERROR_SHOW_MS;
    s->dirty = true;
}

/* R4: called only for sale.closed and for "ready". */
static void enter_closed(sb_sale_t *s, sb_sale_end_t why, sb_ms_t now)
{
    s->state = SB_SALE_CLOSED;
    sb_amount_reset(&s->entry);
    s->end = why;
    s->closed_at = now;
    /* Nobody knows whether the customer has paid: somebody must read that. */
    s->deadline = why == SB_SALE_END_UNKNOWN ? 0u : now + SB_SALE_CLOSED_SHOW_MS;
    s->dirty = true;
}

static sb_sale_end_t end_of(sb_link_closed_t reason)
{
    switch (reason) {
    case SB_LINK_CLOSED_EXPIRED: return SB_SALE_END_EXPIRED;
    case SB_LINK_CLOSED_CANCELLED: return SB_SALE_END_CANCELLED;
    case SB_LINK_CLOSED_FAILED: return SB_SALE_END_FAILED;
    case SB_LINK_CLOSED_UNKNOWN:
    default: return SB_SALE_END_UNKNOWN;
    }
}

static void cancel_at_server(sb_sale_t *s, const char *sale_id)
{
    if (s->online && sale_id[0] != '\0') {
        (void)s->io.send_cancel(s->io.ctx, sale_id);
    }
}

static void try_send_create(sb_sale_t *s)
{
    if (s->online && !s->create_sent) {
        s->create_sent = s->io.send_create(s->io.ctx, s->ref, s->amount);
    }
}

static void try_send_cancel(sb_sale_t *s)
{
    if (s->online && s->cancel_wanted && !s->cancel_sent && s->sale_id[0] != '\0') {
        s->cancel_sent = s->io.send_cancel(s->io.ctx, s->sale_id);
    }
}

/*
 * The server's QR for the request this device is tracking (s->ref and
 * s->amount are set). From sale.qr, or from "sale" inside "ready".
 */
static void accept_qr(sb_sale_t *s, const sb_link_sale_t *q, sb_ms_t now)
{
    if (q->amount != s->amount) {
        /* R1: not the amount this device asked for. Show no QR. */
        cancel_at_server(s, q->sale);
        enter_error(s, SB_SALE_ERR_AMOUNT_MISMATCH, now);
        return;
    }
    if (q->upi_len == 0u || q->upi_len > s->qr_max || q->upi_len >= sizeof s->upi) {
        cancel_at_server(s, q->sale);
        enter_error(s, SB_SALE_ERR_QR_TOO_LONG, now);
        return;
    }
    copy_str(s->sale_id, sizeof s->sale_id, q->sale);
    memcpy(s->upi, q->upi, q->upi_len);
    s->upi[q->upi_len] = '\0';
    s->upi_len = q->upi_len;
    s->expires_at = now + (uint64_t)q->ttl_s * 1000u;
    s->state = q->ttl_s > 0u ? SB_SALE_SHOWING : SB_SALE_CHECKING;
    sb_amount_reset(&s->entry);
    s->hint = SB_SALE_HINT_NONE;
    s->dirty = true;
    try_send_cancel(s);
}

static void begin_request(sb_sale_t *s, sb_ms_t now)
{
    uint8_t raw[SB_LINK_ID_HEX / 2u];

    forget_sale(s);
    if (!s->io.random(s->io.ctx, raw, sizeof raw)) {
        enter_error(s, SB_SALE_ERR_DEVICE, now);
        return;
    }
    sb_link_hex(raw, sizeof raw, s->ref);
    s->amount = sb_amount_value(&s->entry);
    remember(s, s->ref, s->amount);
    s->state = SB_SALE_REQUESTING;
    s->deadline = now + SB_SALE_REQUEST_TIMEOUT_MS;
    s->hint = SB_SALE_HINT_NONE;
    s->dirty = true;
    try_send_create(s);
}

static void say(sb_sale_t *s, sb_sale_say_t kind, sb_paise_t amount, uint64_t msg, bool voice,
                bool speak_amount)
{
    s->last.msg = msg;
    s->last.test = s->test;
    s->last.kind = kind;
    s->last.amount = amount;
    s->last.voice = voice;
    s->last.speak_amount = speak_amount;
    s->last.lang = s->lang;
    s->last.repeat = false;
    s->has_last = true;
    s->io.announce(s->io.ctx, &s->last);
}

/* ---- messages ------------------------------------------------------- */

static void on_ready(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    const sb_link_sale_t *open = m->u.ready.has_sale ? &m->u.ready.sale : NULL;
    bool ours = open != NULL && tracking(s) && streq(open->ref, s->ref);

    s->online = true;
    s->create_sent = false;
    s->cancel_sent = false;
    copy_str(s->payee, sizeof s->payee, m->u.ready.cfg.payee);
    s->lang = m->u.ready.cfg.lang;
    s->test = m->u.ready.cfg.test;
    (void)sb_amount_set_limits(&s->entry, m->u.ready.cfg.min, m->u.ready.cfg.max);
    s->dirty = true;

    switch (s->state) {
    case SB_SALE_IDLE:
        if (open == NULL) {
            break;
        }
        if (streq(open->ref, s->abandoned_ref) || !sb_amount_is_empty(&s->entry)) {
            cancel_at_server(s, open->sale);
        } else {
            /* A restart during a sale: show it again. If this device still
             * remembers asking for it, the amount it asked for stands (R1). */
            const sb_sale_past_t *past = recall(s, open->ref);

            forget_sale(s);
            copy_str(s->ref, sizeof s->ref, open->ref);
            s->amount = past != NULL ? past->amount : open->amount;
            remember(s, s->ref, s->amount);
            accept_qr(s, open, now);
        }
        break;
    case SB_SALE_REQUESTING:
        if (ours) {
            accept_qr(s, open, now);
        } else {
            /* The request did not arrive, or never left: send it (again).
             * The same ref can never make a second sale. */
            try_send_create(s);
            s->deadline = now + SB_SALE_REQUEST_TIMEOUT_MS;
        }
        break;
    case SB_SALE_SHOWING:
    case SB_SALE_CHECKING:
        if (ours) {
            if (!streq(open->sale, s->sale_id)) {
                enter_error(s, SB_SALE_ERR_BAD_REPLY, now);
            } else {
                accept_qr(s, open, now); /* the server's seconds replace ours */
            }
        } else {
            /* R4: this sale is not open any more. How it ended is in
             * "closed", or not known here. */
            bool told = m->u.ready.has_closed && streq(m->u.ready.closed_sale, s->sale_id);

            if (open != NULL) {
                cancel_at_server(s, open->sale);
            }
            enter_closed(s, told ? end_of(m->u.ready.closed_reason) : SB_SALE_END_UNKNOWN, now);
        }
        break;
    case SB_SALE_PAID:
    case SB_SALE_CLOSED:
    case SB_SALE_ERROR:
    default:
        if (open != NULL) {
            cancel_at_server(s, open->sale);
        }
        break;
    }
}

static void on_qr(sb_sale_t *s, const sb_link_sale_t *q, sb_ms_t now)
{
    bool ours = tracking(s) && streq(q->ref, s->ref);

    if (ours && s->state == SB_SALE_REQUESTING) {
        accept_qr(s, q, now);
    } else if (ours && (s->state == SB_SALE_SHOWING || s->state == SB_SALE_CHECKING)) {
        /* A second answer to a request that was sent twice. */
        if (!streq(q->sale, s->sale_id)) {
            enter_error(s, SB_SALE_ERR_BAD_REPLY, now);
        } else {
            accept_qr(s, q, now);
        }
    } else {
        /* Nothing on this screen will show it: do not leave it payable. */
        cancel_at_server(s, q->sale);
    }
}

static void on_rejected(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    if (s->state != SB_SALE_REQUESTING || !streq(m->u.sale_rejected.ref, s->ref)) {
        return;
    }
    switch (m->u.sale_rejected.code) {
    case SB_LINK_REJECT_AMOUNT: enter_error(s, SB_SALE_ERR_REJECT_AMOUNT, now); break;
    case SB_LINK_REJECT_BUSY: enter_error(s, SB_SALE_ERR_REJECT_BUSY, now); break;
    case SB_LINK_REJECT_GATEWAY: enter_error(s, SB_SALE_ERR_REJECT_GATEWAY, now); break;
    case SB_LINK_REJECT_DISABLED: enter_error(s, SB_SALE_ERR_REJECT_DISABLED, now); break;
    case SB_LINK_REJECT_RATE:
    default: enter_error(s, SB_SALE_ERR_REJECT_RATE, now); break;
    }
}

static void on_closed(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    if ((s->state != SB_SALE_SHOWING && s->state != SB_SALE_CHECKING) ||
        s->sale_id[0] == '\0' || !streq(m->u.sale_closed.sale, s->sale_id)) {
        return;
    }
    enter_closed(s, end_of(m->u.sale_closed.reason), now);
}

/* R2: the only place a payment is announced and the only way into PAID. */
static void on_paid(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    const sb_sale_past_t *past = recall(s, m->u.sale_paid.ref);
    sb_paise_t amount = m->u.sale_paid.amount;
    uint64_t msg = m->u.sale_paid.msg;
    bool on_screen = tracking(s) && streq(m->u.sale_paid.ref, s->ref) &&
                     (s->state == SB_SALE_REQUESTING || s->state == SB_SALE_SHOWING ||
                      s->state == SB_SALE_CHECKING || s->state == SB_SALE_CLOSED);
    sb_sale_say_t kind = m->u.sale_paid.late ? SB_SALE_SAY_LATE_PAYMENT : SB_SALE_SAY_PAYMENT;
    /* Protocol 6: older than 600 s gets a tone and the screen only. */
    bool voice = m->u.sale_paid.age_s <= SB_SALE_VOICE_MAX_AGE_S;

    if (on_screen && s->sale_id[0] != '\0' && !streq(m->u.sale_paid.sale, s->sale_id)) {
        /* Our reference, but another sale: announce nothing. */
        enter_error(s, SB_SALE_ERR_BAD_REPLY, now);
        s->deadline = 0; /* somebody has paid: it stays until a key */
        report_handled(s, msg);
        return;
    }
    if (past != NULL && past->amount != amount) {
        /* R1: not the amount this device asked for. Announce nothing. */
        if (on_screen) {
            enter_error(s, SB_SALE_ERR_AMOUNT_MISMATCH, now);
            s->deadline = 0;
        } else {
            add_keep(s, SB_SALE_SAY_MISMATCH, amount, 0, false, now);
        }
        report_handled(s, msg);
        return;
    }
    if (on_screen) {
        s->state = SB_SALE_PAID;
        sb_amount_reset(&s->entry);
        s->late = m->u.sale_paid.late;
        s->amount = amount;
        s->paid_msg = msg;
        s->paid_silent = false;
        s->paid_at = now;
        s->deadline = voice ? now + SB_SALE_PAID_SHOW_MS : 0u;
        s->dirty = true;
    } else if (voice) {
        set_notice(s, kind, amount, msg, now);
    } else {
        add_keep(s, kind, amount, msg, false, now);
    }
    s->last_at = now;
    s->last_age_s = m->u.sale_paid.age_s;
    say(s, kind, amount, msg, voice, true);
}

static void on_alert(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    sb_sale_say_t kind = m->u.alert.code == SB_LINK_ALERT_MISMATCH ? SB_SALE_SAY_ALERT_MISMATCH
                                                                 : SB_SALE_SAY_ALERT_ORPHAN;

    add_keep(s, kind, m->u.alert.amount, m->u.alert.msg, false, now);
    s->last_at = now;
    s->last_age_s = 0;
    /* Never a success announcement: the phrase, without any amount. */
    say(s, kind, m->u.alert.amount, m->u.alert.msg, true, false);
}

void sb_sale_unheard(sb_sale_t *s, const sb_sale_announce_t *what, sb_ms_t now)
{
    if (s == NULL || what == NULL || what->msg == 0u || s->io.show == NULL) {
        return;
    }
    if (s->state == SB_SALE_PAID && s->paid_msg == what->msg) {
        s->paid_silent = true;
        s->paid_at = now;
        s->deadline = 0;
        s->dirty = true;
    } else {
        add_keep(s, what->kind, what->amount, what->msg, true, now);
        if (s->notice != SB_SALE_SAY_NONE && s->notice_msg == what->msg) {
            /* It says the same, but does not ask for a key: make way. */
            s->notice = SB_SALE_SAY_NONE;
            s->notice_amount = 0;
            s->keep_since = now;
        }
    }
    flush(s, now);
}

void sb_sale_on_message(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now)
{
    if (s == NULL || m == NULL || s->io.show == NULL) {
        return;
    }
    switch (m->type) {
    case SB_LINK_MSG_READY: on_ready(s, m, now); break;
    case SB_LINK_MSG_SALE_QR: on_qr(s, &m->u.sale_qr, now); break;
    case SB_LINK_MSG_SALE_REJECTED: on_rejected(s, m, now); break;
    case SB_LINK_MSG_SALE_CLOSED: on_closed(s, m, now); break;
    case SB_LINK_MSG_SALE_PAID: on_paid(s, m, now); break;
    case SB_LINK_MSG_ALERT: on_alert(s, m, now); break;
    case SB_LINK_MSG_OTA_OFFER:
    default: break; /* not the sale's business */
    }
    flush(s, now);
}

void sb_sale_heard(sb_sale_t *s, uint64_t msg)
{
    unsigned i;

    if (s == NULL) {
        return;
    }
    for (i = 0; msg != 0u && i < s->keep_count; i++) {
        if (s->keep[i].msg == msg) {
            s->keep[i].msg = 0;
        }
    }
}

void sb_sale_on_link_down(sb_sale_t *s, sb_ms_t now)
{
    if (s == NULL || s->io.show == NULL) {
        return;
    }
    /* Nothing else changes: the QR stays up, and no state is left (R3, R4). */
    if (s->online) {
        s->online = false;
        s->dirty = true;
    }
    s->create_sent = false;
    s->cancel_sent = false;
    flush(s, now);
}

/* ---- keys ----------------------------------------------------------- */

static void key_idle(sb_sale_t *s, sb_key_t key, sb_ms_t now)
{
    s->entry_at = now;
    switch (sb_amount_key(&s->entry, key)) {
    case SB_AMOUNT_KEY_EDITED:
        s->hint = SB_SALE_HINT_NONE;
        s->dirty = true;
        break;
    case SB_AMOUNT_KEY_REFUSED_HIGH:
    case SB_AMOUNT_KEY_ENTER_HIGH:
        s->hint = SB_SALE_HINT_TOO_HIGH;
        s->dirty = true;
        break;
    case SB_AMOUNT_KEY_REFUSED_DECIMALS:
        s->hint = SB_SALE_HINT_TWO_DECIMALS;
        s->dirty = true;
        break;
    case SB_AMOUNT_KEY_ENTER_EMPTY:
        s->hint = SB_SALE_HINT_ENTER_AMOUNT;
        s->dirty = true;
        break;
    case SB_AMOUNT_KEY_ENTER_LOW:
        s->hint = SB_SALE_HINT_TOO_LOW;
        s->dirty = true;
        break;
    case SB_AMOUNT_KEY_ENTER_OK:
        begin_request(s, now);
        break;
    case SB_AMOUNT_KEY_REFUSED_DOT:
        break;
    case SB_AMOUNT_KEY_NONE:
    default:
        if (key == SB_KEY_CANCEL) {
            /* Cancel on the amount screen empties the line. */
            sb_amount_reset(&s->entry);
            s->hint = SB_SALE_HINT_NONE;
            s->dirty = true;
        } else if (key == SB_KEY_MENU && s->io.menu != NULL) {
            s->io.menu(s->io.ctx);
        }
        break;
    }
}

/*
 * Repeat. Nothing while a sale is open, or a customer who has not paid could
 * make the box speak of a payment (R2). Otherwise the last announcement, for
 * two minutes, marked as a repeat.
 */
static void key_repeat(sb_sale_t *s, sb_ms_t now)
{
    sb_sale_announce_t again;

    if (s->state != SB_SALE_IDLE && s->state != SB_SALE_PAID && s->state != SB_SALE_CLOSED) {
        return;
    }
    if (!s->has_last || now - s->last_at >= SB_SALE_REPEAT_MS) {
        s->has_last = false;
        s->hint = SB_SALE_HINT_NO_RECENT; /* only the amount screen shows it */
        s->dirty = true;
        return;
    }
    again = s->last;
    again.repeat = true;
    again.msg = 0;
    again.lang = s->lang; /* it may have come before the first "ready" */
    again.test = s->test;
    if (again.kind == SB_SALE_SAY_PAYMENT || again.kind == SB_SALE_SAY_LATE_PAYMENT) {
        uint64_t age = s->last_age_s + (now - s->last_at) / 1000u;

        s->notice_age_s = age > UINT32_MAX ? UINT32_MAX : (uint32_t)age;
        set_notice(s, SB_SALE_SAY_LAST, again.amount, 0, now);
    }
    s->io.announce(s->io.ctx, &again);
}

/* A key on the PAID screen. If the screen had to do the speaker's work, the
 * key confirms the payment, provided there was time to read it. */
static void leave_paid(sb_sale_t *s, sb_ms_t now)
{
    if (s->deadline != 0u) {
        return; /* it was spoken, or is being spoken */
    }
    if (now >= s->paid_at + SB_SALE_SEEN_MS) {
        report_handled(s, s->paid_msg);
    } else {
        add_keep(s, s->late ? SB_SALE_SAY_LATE_PAYMENT : SB_SALE_SAY_PAYMENT, s->amount,
                 s->paid_msg, s->paid_silent, now);
    }
}

/* Any key on PAID, CLOSED or ERROR. A digit or the dot already belongs to the
 * next amount: 1 2 5 typed on the PAID screen is 125, not 25. */
static void next_amount(sb_sale_t *s, sb_key_t key, sb_ms_t now)
{
    enter_idle(s);
    if (sb_key_digit(key) >= 0 || key == SB_KEY_DOT) {
        sb_amount_reset(&s->entry); /* after an ERROR the old one is still there */
        key_idle(s, key, now);
    }
}

void sb_sale_on_key(sb_sale_t *s, sb_key_t key, sb_ms_t now)
{
    if (s == NULL || s->io.show == NULL || key <= SB_KEY_NONE || key >= SB_KEY_COUNT) {
        return;
    }
    if (key == SB_KEY_REPEAT) {
        key_repeat(s, now);
        flush(s, now);
        return;
    }
    if (key == SB_KEY_ENTER && confirm_keep(s, now)) {
        flush(s, now);
        return;
    }
    switch (s->state) {
    case SB_SALE_IDLE:
        key_idle(s, key, now);
        break;
    case SB_SALE_SHOWING:
    case SB_SALE_CHECKING:
        if (key == SB_KEY_CANCEL && !s->cancel_wanted) {
            /* Ask the server; stay here until it answers (6.3). */
            s->cancel_wanted = true;
            s->dirty = true;
            try_send_cancel(s);
        }
        break;
    case SB_SALE_PAID:
        leave_paid(s, now);
        next_amount(s, key, now);
        break;
    case SB_SALE_CLOSED:
        if (key == SB_KEY_CANCEL && s->end == SB_SALE_END_UNKNOWN &&
            now < s->closed_at + SB_SALE_SEEN_MS) {
            break; /* pressed while it was still "Checking payment..." */
        }
        next_amount(s, key, now);
        break;
    case SB_SALE_ERROR:
        next_amount(s, key, now);
        break;
    case SB_SALE_REQUESTING:
    default:
        break;
    }
    flush(s, now);
}

/* ---- time ----------------------------------------------------------- */

void sb_sale_tick(sb_sale_t *s, sb_ms_t now)
{
    if (s == NULL || s->io.show == NULL) {
        return;
    }
    switch (s->state) {
    case SB_SALE_REQUESTING:
        if (now >= s->deadline) {
            /* If the server did open this sale, it must not stay payable. */
            copy_str(s->abandoned_ref, sizeof s->abandoned_ref, s->ref);
            enter_error(s, SB_SALE_ERR_UNREACHABLE, now);
        }
        break;
    case SB_SALE_SHOWING:
        if (now >= s->expires_at) {
            /* R3: our count reached zero. Only the server ends a sale. */
            s->state = SB_SALE_CHECKING;
            s->dirty = true;
        } else if (seconds_left(s, now) != s->shown_seconds) {
            s->dirty = true;
        }
        break;
    case SB_SALE_PAID:
    case SB_SALE_CLOSED:
    case SB_SALE_ERROR:
        if (s->deadline != 0u && now >= s->deadline) {
            enter_idle(s);
        }
        break;
    case SB_SALE_IDLE:
        if (now >= s->entry_at + SB_SALE_ENTRY_FORGET_MS &&
            (!sb_amount_is_empty(&s->entry) || s->hint != SB_SALE_HINT_NONE)) {
            sb_amount_reset(&s->entry);
            s->hint = SB_SALE_HINT_NONE;
            s->dirty = true;
        }
        break;
    case SB_SALE_CHECKING:
    default:
        break;
    }
    if (s->notice != SB_SALE_SAY_NONE && now >= s->notice_until) {
        s->notice = SB_SALE_SAY_NONE;
        s->notice_amount = 0;
        s->keep_since = now; /* one that was covered is on the screen again */
        s->keep_next = false;
        s->dirty = true;
    }
    flush(s, now);
}

/* ---- from an announcement to clips ---------------------------------- */

bool sb_sale_announce_clips(const sb_sale_announce_t *what, sb_clip_id_t *out, size_t cap,
                            size_t *count)
{
    sb_voice_kind_t kind;
    sb_paise_t amount = SB_VOICE_NO_AMOUNT;
    sb_voice_status_t st;
    size_t mark = 0;

    if (count != NULL) {
        *count = 0;
    }
    if (what == NULL || out == NULL || count == NULL) {
        return false;
    }
    switch (what->kind) {
    case SB_SALE_SAY_PAYMENT: kind = SB_VOICE_PAYMENT_RECEIVED; break;
    case SB_SALE_SAY_LATE_PAYMENT: kind = SB_VOICE_LATE_PAYMENT_RECEIVED; break;
    case SB_SALE_SAY_ALERT_MISMATCH: kind = SB_VOICE_AMOUNT_MISMATCH; break;
    case SB_SALE_SAY_ALERT_ORPHAN: kind = SB_VOICE_UNMATCHED_PAYMENT; break;
    case SB_SALE_SAY_NONE:
    case SB_SALE_SAY_MISMATCH:
    case SB_SALE_SAY_LAST:
    default: return false;
    }
    if (what->repeat && what->speak_amount) {
        kind = SB_VOICE_LAST_PAYMENT; /* never "received" a second time */
    }
    if (!what->voice) {
        return true; /* tone only */
    }
    if (what->speak_amount && what->amount >= 1u && what->amount <= SB_PAISE_HARD_MAX) {
        amount = what->amount;
    }
    if (what->test) {
        if (cap == 0u) {
            return false;
        }
        out[0] = what->lang == SB_LANG_MODE_HI ? SB_CLIP_HI_TEST : SB_CLIP_EN_TEST;
        mark = 1;
    }
    st = sb_voice_announce(kind, what->lang, amount, out + mark, cap - mark, count);
    if (st != SB_VOICE_OK) {
        return false; /* *count is 0 */
    }
    *count += mark;
    return true;
}

/* ---- life cycle ----------------------------------------------------- */

bool sb_sale_init(sb_sale_t *s, const sb_sale_io_t *io, size_t qr_max_bytes)
{
    if (s == NULL) {
        return false;
    }
    memset(s, 0, sizeof *s);
    s->view.upi = "";
    s->view.payee = s->payee;
    if (io == NULL || io->random == NULL || io->send_create == NULL || io->send_cancel == NULL ||
        io->show == NULL || io->announce == NULL) {
        return false;
    }
    s->io = *io;
    s->state = SB_SALE_IDLE;
    s->lang = SB_LANG_MODE_EN;
    s->qr_max = qr_max_bytes == 0u ? SB_SALE_QR_MAX_DEFAULT : qr_max_bytes;
    if (s->qr_max > SB_LINK_UPI_BYTES) {
        s->qr_max = SB_LINK_UPI_BYTES;
    }
    sb_amount_init(&s->entry, SB_PAISE_DEFAULT_MIN, SB_PAISE_DEFAULT_MAX);
    s->dirty = true;
    flush(s, 0);
    return true;
}

sb_sale_state_t sb_sale_state(const sb_sale_t *s)
{
    return s == NULL ? SB_SALE_IDLE : s->state;
}

const sb_sale_view_t *sb_sale_view(const sb_sale_t *s)
{
    return s == NULL ? NULL : &s->view;
}
