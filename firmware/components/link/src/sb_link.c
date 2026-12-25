/*
 * sb_link.c - the device side of the device link. See sb_link.h.
 *
 * Section numbers in comments are those of docs/protocol.md.
 */
#include "sb_link.h"

#include <string.h>

#include "sb_json.h"

#define DIR_DEVICE 0x44u /* "D": device to server */
#define DIR_SERVER 0x53u /* "S": server to device */
#define HEAD_LEN 9u      /* dir || seq (8 bytes, big-endian) */

#define HS_CTX_LEN (SB_LINK_ID_HEX + 1u + 2u * SB_LINK_NONCE_LEN) /* 49 */
#define LABEL_MAX 24u

_Static_assert(HS_CTX_LEN == 49u, "ctx is 16 + 1 + 16 + 16 bytes (section 3)");
_Static_assert(sizeof(((sb_link_t *)0)->hs_ctx) == HS_CTX_LEN, "hs_ctx size");
_Static_assert(SB_LINK_MIN_FRAME == 34u, "section 4, receiver rule 1");
_Static_assert(SB_LINK_TX_PAYLOAD_MAX <= SB_LINK_MAX_PAYLOAD, "device payloads obey section 4");

static const char LABEL_DEVICE_PROOF[] = "upisb1/device-proof";
static const char LABEL_SERVER_PROOF[] = "upisb1/server-proof";
static const char LABEL_SESSION_KEY[] = "upisb1/session-key";

/* Section 7: 1, 2, 4, 8, 15, 30 seconds, then every 30 seconds. */
static const uint16_t BACKOFF_S[] = { 1, 2, 4, 8, 15, 30 };
#define BACKOFF_STEPS (sizeof BACKOFF_S / sizeof BACKOFF_S[0])

static const char *const POWER_WORDS[] = { "default", "1500", "3000" };
static const char *const RESET_WORDS[] = { "poweron", "software", "watchdog",
                                           "brownout", "panic", "other" };
static const char *const REJECT_WORDS[] = { "amount", "busy", "gateway", "disabled", "rate" };
static const char *const CLOSED_WORDS[] = { "expired", "cancelled", "failed", "unknown" };
static const char *const ALERT_WORDS[] = { "mismatch", "orphan" };
static const char *const LANG_WORDS[] = { "en", "hi", "en+hi" };

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

/* ---- small helpers -------------------------------------------------- */

bool sb_link_ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    volatile uint8_t diff = 0;
    size_t i;

    if (a == NULL || b == NULL) {
        return false;
    }
    /* Every byte is always read: the time does not depend on where the
     * first difference is. */
    for (i = 0; i < n; i++) {
        diff = (uint8_t)(diff | (uint8_t)(a[i] ^ b[i]));
    }
    return diff == 0u;
}

void sb_link_wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;

    if (p == NULL) {
        return;
    }
    while (n > 0u) {
        *v++ = 0u;
        n--;
    }
}

static bool is_lower_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

bool sb_link_is_hex(const char *s, size_t n)
{
    size_t i;

    if (s == NULL) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if (!is_lower_hex(s[i])) { /* also stops at an early NUL */
            return false;
        }
    }
    return s[n] == '\0';
}

void sb_link_hex(const uint8_t *in, size_t len, char *out)
{
    static const char digits[] = "0123456789abcdef";
    size_t i;

    for (i = 0; i < len; i++) {
        out[2u * i] = digits[in[i] >> 4];
        out[2u * i + 1u] = digits[in[i] & 0x0Fu];
    }
    out[2u * len] = '\0';
}

/* s holds exactly 2 * n lowercase hex characters (checked by the caller). */
static void unhex(const char *s, uint8_t *out, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        char hi = s[2u * i];
        char lo = s[2u * i + 1u];
        unsigned h = (hi <= '9') ? (unsigned)(hi - '0') : (unsigned)(hi - 'a') + 10u;
        unsigned w = (lo <= '9') ? (unsigned)(lo - '0') : (unsigned)(lo - 'a') + 10u;
        out[i] = (uint8_t)((h << 4) | w);
    }
}

static void put_be64(uint8_t *out, uint64_t v)
{
    unsigned i;

    for (i = 0; i < 8u; i++) {
        out[i] = (uint8_t)(v >> (56u - 8u * i));
    }
}

/* ---- field readers for server messages ------------------------------ */

/*
 * A string field. It must be present, a string, valid, at most max_chars
 * code points and at most max_bytes bytes, and not empty unless allowed.
 * cap is the size of out.
 */
static bool f_str(sb_json_val_t obj, const char *key, char *out, size_t cap, size_t max_chars,
                  size_t max_bytes, bool allow_empty, size_t *len_out)
{
    sb_json_val_t v;
    size_t bytes = 0;
    size_t chars = 0;

    if (!sb_json_object_get(obj, key, &v) || !sb_json_get_string(v, out, cap, &bytes, &chars)) {
        return false;
    }
    if (chars > max_chars || bytes > max_bytes || (!allow_empty && bytes == 0u)) {
        out[0] = '\0';
        return false;
    }
    if (len_out != NULL) {
        *len_out = bytes;
    }
    return true;
}

/* Exactly n lowercase hex characters. out holds n + 1 bytes. */
static bool f_hex(sb_json_val_t obj, const char *key, char *out, size_t n)
{
    size_t bytes = 0;

    if (!f_str(obj, key, out, n + 1u, n, n, false, &bytes) || bytes != n ||
        !sb_link_is_hex(out, n)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

static bool f_uint(sb_json_val_t obj, const char *key, uint64_t max, uint64_t *out)
{
    sb_json_val_t v;

    return sb_json_object_get(obj, key, &v) && sb_json_get_uint(v, max, out);
}

static bool f_u32(sb_json_val_t obj, const char *key, uint32_t *out)
{
    uint64_t v = 0;

    if (!f_uint(obj, key, UINT32_MAX, &v)) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

/* An amount in paise: lowest .. SB_PAISE_HARD_MAX. */
static bool f_amount(sb_json_val_t obj, const char *key, sb_paise_t lowest, sb_paise_t *out)
{
    uint64_t v = 0;

    if (!f_uint(obj, key, SB_PAISE_HARD_MAX, &v) || v < lowest) {
        return false;
    }
    *out = v;
    return true;
}

static bool f_bool(sb_json_val_t obj, const char *key, bool *out)
{
    sb_json_val_t v;

    return sb_json_object_get(obj, key, &v) && sb_json_get_bool(v, out);
}

/* A string that must be one of the words; *index gets its position. */
static bool f_word(sb_json_val_t obj, const char *key, const char *const *words, size_t count,
                   unsigned *index)
{
    char buf[16];
    size_t i;

    if (!f_str(obj, key, buf, sizeof buf, sizeof buf - 1u, sizeof buf - 1u, false, NULL)) {
        return false;
    }
    for (i = 0; i < count; i++) {
        if (strcmp(buf, words[i]) == 0) {
            *index = (unsigned)i;
            return true;
        }
    }
    return false;
}

static bool f_sale_id(sb_json_val_t obj, char out[SB_LINK_SALE_ID_SIZE])
{
    return f_str(obj, "sale", out, SB_LINK_SALE_ID_SIZE, SB_LINK_SALE_ID_CHARS,
                 SB_LINK_SALE_ID_SIZE - 1u, false, NULL);
}

/* The five fields of an open sale (sale.qr, and "sale" inside ready). */
static bool parse_sale(sb_json_val_t obj, sb_link_sale_t *s)
{
    if (!f_sale_id(obj, s->sale) || !f_hex(obj, "ref", s->ref, SB_LINK_ID_HEX) ||
        !f_amount(obj, "amount", 1u, &s->amount) ||
        !f_str(obj, "upi", s->upi, sizeof s->upi, SB_LINK_UPI_BYTES, SB_LINK_UPI_BYTES, false,
               &s->upi_len) ||
        !f_u32(obj, "ttl", &s->ttl_s)) {
        return false;
    }
    /* "the gateway's upi:// string" (section 5.2) */
    return s->upi_len >= 6u && memcmp(s->upi, "upi://", 6) == 0;
}

/* { "sale", "reason" }: "sale.closed", and "closed" inside "ready". */
static bool parse_closed(sb_json_val_t obj, char sale[SB_LINK_SALE_ID_SIZE],
                         sb_link_closed_t *reason)
{
    unsigned word = 0;

    if (!f_sale_id(obj, sale) ||
        !f_word(obj, "reason", CLOSED_WORDS, COUNT_OF(CLOSED_WORDS), &word)) {
        return false;
    }
    *reason = (sb_link_closed_t)word;
    return true;
}

static bool parse_ready(sb_json_val_t obj, sb_link_msg_t *m)
{
    sb_json_val_t cfg;
    sb_json_val_t sale;
    sb_json_val_t closed;
    sb_json_val_t test;
    unsigned lang = 0;

    if (!f_uint(obj, "time", SB_JSON_MAX_UINT, &m->u.ready.time)) {
        return false;
    }
    if (!sb_json_object_get(obj, "cfg", &cfg) || sb_json_type(cfg) != SB_JSON_OBJECT) {
        return false;
    }
    if (!f_str(cfg, "payee", m->u.ready.cfg.payee, sizeof m->u.ready.cfg.payee,
               SB_LINK_NAME_CHARS, sizeof m->u.ready.cfg.payee - 1u, true, NULL) ||
        !f_amount(cfg, "min", 1u, &m->u.ready.cfg.min) ||
        !f_amount(cfg, "max", 1u, &m->u.ready.cfg.max) ||
        m->u.ready.cfg.min > m->u.ready.cfg.max || !f_u32(cfg, "ttl", &m->u.ready.cfg.ttl_s) ||
        !f_word(cfg, "lang", LANG_WORDS, COUNT_OF(LANG_WORDS), &lang)) {
        return false;
    }
    m->u.ready.cfg.lang = (sb_lang_mode_t)lang;
    /* Optional; absent means a real gateway. */
    if (sb_json_object_get(cfg, "test", &test) &&
        !sb_json_get_bool(test, &m->u.ready.cfg.test)) {
        return false;
    }
    /* Optional; absent or null means that no sale has ended unpaid yet. */
    if (sb_json_object_get(obj, "closed", &closed) && sb_json_type(closed) != SB_JSON_NULL) {
        if (sb_json_type(closed) != SB_JSON_OBJECT ||
            !parse_closed(closed, m->u.ready.closed_sale, &m->u.ready.closed_reason)) {
            return false;
        }
        m->u.ready.has_closed = true;
    }

    if (!sb_json_object_get(obj, "sale", &sale)) {
        return false; /* "sale" must be there: null or an object */
    }
    if (sb_json_type(sale) == SB_JSON_NULL) {
        m->u.ready.has_sale = false;
        return true;
    }
    if (sb_json_type(sale) != SB_JSON_OBJECT) {
        return false;
    }
    m->u.ready.has_sale = true;
    return parse_sale(sale, &m->u.ready.sale);
}

/* Section 6: message numbers start at 1. In "hello", "last" is 0 for none. */
static bool f_msg(sb_json_val_t obj, uint64_t *out)
{
    return f_uint(obj, "msg", SB_JSON_MAX_UINT, out) && *out != 0u;
}

static bool parse_paid(sb_json_val_t obj, sb_link_msg_t *m)
{
    sb_json_val_t payer;

    if (!f_msg(obj, &m->u.sale_paid.msg) ||
        !f_sale_id(obj, m->u.sale_paid.sale) ||
        !f_hex(obj, "ref", m->u.sale_paid.ref, SB_LINK_ID_HEX) ||
        !f_amount(obj, "amount", 1u, &m->u.sale_paid.amount) ||
        !f_bool(obj, "late", &m->u.sale_paid.late) || !f_u32(obj, "age", &m->u.sale_paid.age_s)) {
        return false;
    }
    /* payer is optional: absent, null or a string of at most 32 characters. */
    m->u.sale_paid.has_payer = false;
    if (sb_json_object_get(obj, "payer", &payer) && sb_json_type(payer) != SB_JSON_NULL) {
        if (!f_str(obj, "payer", m->u.sale_paid.payer, sizeof m->u.sale_paid.payer,
                   SB_LINK_NAME_CHARS, sizeof m->u.sale_paid.payer - 1u, true, NULL)) {
            return false;
        }
        m->u.sale_paid.has_payer = true;
    }
    return true;
}

static bool parse_offer(sb_json_val_t obj, sb_link_msg_t *m)
{
    char hex[65];
    size_t url_len = 0;
    uint64_t size = 0;

    if (!f_str(obj, "version", m->u.ota_offer.version, sizeof m->u.ota_offer.version,
               SB_LINK_NAME_CHARS, sizeof m->u.ota_offer.version - 1u, false, NULL) ||
        !f_str(obj, "url", m->u.ota_offer.url, sizeof m->u.ota_offer.url, SB_LINK_URL_BYTES,
               SB_LINK_URL_BYTES, false, &url_len) ||
        url_len < 9u || memcmp(m->u.ota_offer.url, "https://", 8) != 0 ||
        !f_hex(obj, "sha256", hex, 64u) || !f_uint(obj, "size", UINT32_MAX, &size) ||
        size == 0u) {
        return false;
    }
    unhex(hex, m->u.ota_offer.sha256, 32u);
    m->u.ota_offer.size = (uint32_t)size;
    return true;
}

int sb_link_parse_server_message(const uint8_t *payload, size_t len, sb_link_msg_t *out)
{
    sb_json_val_t obj;
    sb_json_val_t tv;
    char t[16];
    unsigned word = 0;
    bool ok;

    if (payload == NULL || out == NULL || len > SB_LINK_MAX_PAYLOAD) {
        return -1;
    }
    memset(out, 0, sizeof *out);
    /* Rule 3: a JSON object with a string "t". */
    if (!sb_json_parse_object(payload, len, &obj) || !sb_json_object_get(obj, "t", &tv) ||
        sb_json_type(tv) != SB_JSON_STRING) {
        return -1;
    }
    if (!sb_json_get_string(tv, t, sizeof t, NULL, NULL)) {
        return 0; /* longer than any type we know: an unknown type */
    }

    if (strcmp(t, "ready") == 0) {
        out->type = SB_LINK_MSG_READY;
        ok = parse_ready(obj, out);
    } else if (strcmp(t, "sale.qr") == 0) {
        out->type = SB_LINK_MSG_SALE_QR;
        ok = parse_sale(obj, &out->u.sale_qr);
    } else if (strcmp(t, "sale.rejected") == 0) {
        out->type = SB_LINK_MSG_SALE_REJECTED;
        ok = f_hex(obj, "ref", out->u.sale_rejected.ref, SB_LINK_ID_HEX) &&
             f_word(obj, "code", REJECT_WORDS, COUNT_OF(REJECT_WORDS), &word);
        out->u.sale_rejected.code = (sb_link_reject_t)word;
    } else if (strcmp(t, "sale.closed") == 0) {
        out->type = SB_LINK_MSG_SALE_CLOSED;
        ok = parse_closed(obj, out->u.sale_closed.sale, &out->u.sale_closed.reason);
    } else if (strcmp(t, "sale.paid") == 0) {
        out->type = SB_LINK_MSG_SALE_PAID;
        ok = parse_paid(obj, out);
    } else if (strcmp(t, "alert") == 0) {
        out->type = SB_LINK_MSG_ALERT;
        ok = f_msg(obj, &out->u.alert.msg) &&
             f_word(obj, "code", ALERT_WORDS, COUNT_OF(ALERT_WORDS), &word) &&
             f_amount(obj, "amount", 0u, &out->u.alert.amount);
        out->u.alert.code = (sb_link_alert_t)word;
    } else if (strcmp(t, "ota.offer") == 0) {
        out->type = SB_LINK_MSG_OTA_OFFER;
        ok = parse_offer(obj, out);
    } else {
        return 0; /* rule 3: an unknown "t" is ignored */
    }
    if (!ok) {
        memset(out, 0, sizeof *out);
        return -1;
    }
    return 1;
}

/* ---- connection state ----------------------------------------------- */

static bool is_connected(const sb_link_t *l)
{
    return l->state >= SB_LINK_CHALLENGE;
}

static void wipe_session(sb_link_t *l)
{
    sb_link_wipe(l->k_s, sizeof l->k_s);
    sb_link_wipe(l->hs_ctx, sizeof l->hs_ctx);
    l->rx_seq = 0;
    l->tx_seq = 0;
    l->ping_outstanding = false;
}

/* The next delay of the back-off table, varied by +/- 20 %. */
static uint32_t backoff_delay(sb_link_t *l)
{
    uint32_t base_ms = (uint32_t)BACKOFF_S[l->backoff_step] * 1000u;
    uint32_t permille = 1000u;
    uint8_t r[4];

    if (l->backoff_step + 1u < BACKOFF_STEPS) {
        l->backoff_step++;
    }
    if (l->io.random(l->io.ctx, r, sizeof r)) {
        uint32_t v = ((uint32_t)r[0] << 24) | ((uint32_t)r[1] << 16) | ((uint32_t)r[2] << 8) |
                     (uint32_t)r[3];
        /* 800 .. 1200 */
        permille = 1000u - SB_LINK_JITTER_PERMILLE + v % (2u * SB_LINK_JITTER_PERMILLE + 1u);
    }
    /* At most 30 000 * 1200: fits 32 bits. */
    return base_ms / 1000u * permille;
}

/*
 * The connection, or the attempt, is over. Forget the session, tell the
 * transport to close if it is ours to close (close_code != 0), and plan the
 * next attempt.
 */
static void link_down(sb_link_t *l, sb_link_down_t why, uint16_t close_code, sb_ms_t now)
{
    uint32_t conn = l->conn;
    uint32_t delay;

    /* Section 7: the delay resets after a connection has stayed up 60 s.
     * "Up" is counted from the moment the server proved itself. */
    if (l->state >= SB_LINK_SYNCING && now >= l->verified_at &&
        now - l->verified_at >= SB_LINK_STABLE_MS) {
        l->backoff_step = 0;
    }
    wipe_session(l);

    if (why == SB_LINK_DOWN_NOT_REGISTERED) {
        delay = SB_LINK_RETRY_REFUSED_MS;
    } else if (why == SB_LINK_DOWN_RATE_LIMITED) {
        delay = SB_LINK_RETRY_RATE_MS;
    } else {
        delay = backoff_delay(l);
    }
    l->state = SB_LINK_WAITING;
    l->deadline = now + delay;

    if (close_code != 0u) {
        l->io.close(l->io.ctx, conn, close_code);
    }
    l->io.schedule_reconnect(l->io.ctx, why, delay);
}

static void start_connect(sb_link_t *l, sb_ms_t now)
{
    l->conn++;
    l->state = SB_LINK_CONNECTING;
    l->deadline = now + SB_LINK_CONNECT_TIMEOUT_MS;
    l->io.connect(l->io.ctx, l->conn);
}

/* ---- sending -------------------------------------------------------- */

static char *tx_payload(sb_link_t *l)
{
    return (char *)l->tx + SB_LINK_TAG_LEN;
}

/*
 * Tag and send the n payload bytes at tx_payload(). The send counter moves
 * only when the transport has taken the frame; if it has not, the
 * connection is ended, so the two ends can never count differently.
 */
static bool send_frame(sb_link_t *l, size_t n, sb_ms_t now)
{
    uint8_t head[HEAD_LEN];
    uint32_t conn = l->conn;

    if (n == 0u || n > SB_LINK_TX_PAYLOAD_MAX || l->state < SB_LINK_SYNCING) {
        return false;
    }
    if (l->tx_seq == UINT64_MAX) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return false;
    }
    head[0] = DIR_DEVICE;
    put_be64(head + 1, l->tx_seq);
    if (!l->io.hmac_key(l->io.ctx, l->k_s, head, HEAD_LEN, l->tx + SB_LINK_TAG_LEN, n, l->tx)) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return false;
    }
    if (!l->io.send_binary(l->io.ctx, conn, l->tx, SB_LINK_TAG_LEN + n)) {
        link_down(l, SB_LINK_DOWN_SEND_FAILED, SB_LINK_CLOSE_NORMAL, now);
        return false;
    }
    l->tx_seq++;
    return true;
}

static bool send_ack(sb_link_t *l, uint64_t msg, sb_ms_t now)
{
    sb_json_writer_t w;

    sb_json_w_begin(&w, tx_payload(l), SB_LINK_TX_PAYLOAD_MAX + 1u);
    sb_json_w_string(&w, "t", "ack");
    sb_json_w_uint(&w, "msg", msg);
    return send_frame(l, sb_json_w_finish(&w), now);
}

/* The time of the last event, for sends that the application starts
 * (they carry no time). Used to plan the reconnect if such a send fails. */
static sb_ms_t last_now(const sb_link_t *l)
{
    return l->seen_now;
}

static void note_time(sb_link_t *l, sb_ms_t now)
{
    if (l != NULL && now > l->seen_now) {
        l->seen_now = now;
    }
}

static bool build_status(sb_link_t *l, const sb_link_status_t *st, size_t *n)
{
    sb_json_writer_t w;
    size_t chars = 0;

    if (st == NULL || st->voice == NULL || (unsigned)st->power >= COUNT_OF(POWER_WORDS) ||
        (unsigned)st->reset >= COUNT_OF(RESET_WORDS) ||
        !sb_json_utf8_valid(st->voice, strlen(st->voice), &chars) ||
        chars > SB_LINK_NAME_CHARS) {
        return false;
    }
    sb_json_w_begin(&w, tx_payload(l), SB_LINK_TX_PAYLOAD_MAX + 1u);
    sb_json_w_string(&w, "t", "status");
    sb_json_w_uint(&w, "up", st->up_s);
    sb_json_w_int(&w, "rssi", st->rssi_dbm);
    sb_json_w_uint(&w, "heap", st->heap_bytes);
    sb_json_w_string(&w, "power", POWER_WORDS[st->power]);
    sb_json_w_string(&w, "reset", RESET_WORDS[st->reset]);
    sb_json_w_string(&w, "voice", st->voice);
    *n = sb_json_w_finish(&w);
    return *n != 0u;
}

bool sb_link_send_status(sb_link_t *l, const sb_link_status_t *st)
{
    size_t n = 0;

    if (l == NULL || l->state != SB_LINK_READY || !build_status(l, st, &n)) {
        return false;
    }
    return send_frame(l, n, last_now(l));
}

bool sb_link_send_sale_create(sb_link_t *l, const char *ref, sb_paise_t amount)
{
    sb_json_writer_t w;

    if (l == NULL || l->state != SB_LINK_READY || !sb_link_is_hex(ref, SB_LINK_ID_HEX) ||
        amount < l->cfg.min || amount > l->cfg.max) {
        return false;
    }
    sb_json_w_begin(&w, tx_payload(l), SB_LINK_TX_PAYLOAD_MAX + 1u);
    sb_json_w_string(&w, "t", "sale.create");
    sb_json_w_string(&w, "ref", ref);
    sb_json_w_uint(&w, "amount", amount);
    return send_frame(l, sb_json_w_finish(&w), last_now(l));
}

bool sb_link_send_sale_cancel(sb_link_t *l, const char *sale)
{
    sb_json_writer_t w;
    size_t chars = 0;

    if (l == NULL || l->state != SB_LINK_READY || sale == NULL || sale[0] == '\0' ||
        !sb_json_utf8_valid(sale, strlen(sale), &chars) || chars > SB_LINK_SALE_ID_CHARS) {
        return false;
    }
    sb_json_w_begin(&w, tx_payload(l), SB_LINK_TX_PAYLOAD_MAX + 1u);
    sb_json_w_string(&w, "t", "sale.cancel");
    sb_json_w_string(&w, "sale", sale);
    return send_frame(l, sb_json_w_finish(&w), last_now(l));
}

bool sb_link_send_ota_result(sb_link_t *l, const char *version, bool ok, const char *detail)
{
    sb_json_writer_t w;
    size_t vchars = 0;
    size_t dchars = 0;

    if (l == NULL || l->state != SB_LINK_READY || version == NULL || detail == NULL ||
        !sb_json_utf8_valid(version, strlen(version), &vchars) ||
        vchars > SB_LINK_NAME_CHARS ||
        !sb_json_utf8_valid(detail, strlen(detail), &dchars) ||
        dchars > SB_LINK_DETAIL_CHARS) {
        return false;
    }
    sb_json_w_begin(&w, tx_payload(l), SB_LINK_TX_PAYLOAD_MAX + 1u);
    sb_json_w_string(&w, "t", "ota.result");
    sb_json_w_string(&w, "version", version);
    sb_json_w_bool(&w, "ok", ok);
    sb_json_w_string(&w, "detail", detail);
    return send_frame(l, sb_json_w_finish(&w), last_now(l));
}

/* ---- handshake (section 3) ------------------------------------------ */

/* out = HMAC(K_dev, label || 0x00 || ctx) */
static bool derive(sb_link_t *l, const char *label, uint8_t out[SB_LINK_TAG_LEN])
{
    uint8_t msg[LABEL_MAX + 1u + HS_CTX_LEN];
    size_t n = strlen(label);
    bool ok;

    if (n > LABEL_MAX) {
        return false;
    }
    memcpy(msg, label, n);
    msg[n] = 0x00u;
    memcpy(msg + n + 1u, l->hs_ctx, HS_CTX_LEN);
    ok = l->io.hmac_dev(l->io.ctx, msg, n + 1u + HS_CTX_LEN, out);
    sb_link_wipe(msg, sizeof msg);
    return ok;
}

static void on_challenge(sb_link_t *l, sb_json_val_t obj, sb_ms_t now)
{
    char ns_hex[2u * SB_LINK_NONCE_LEN + 1u];
    char nd_hex[2u * SB_LINK_NONCE_LEN + 1u];
    char proof_hex[2u * SB_LINK_TAG_LEN + 1u];
    uint8_t proof[SB_LINK_TAG_LEN];
    uint8_t *ctx = l->hs_ctx;
    sb_json_writer_t w;
    size_t n;
    uint32_t conn = l->conn;

    /* Device rule 1: ns must be exactly 32 hex characters. */
    if (!f_hex(obj, "ns", ns_hex, 2u * SB_LINK_NONCE_LEN)) {
        link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    /* ctx = ASCII(id) || 0x00 || ns || nd */
    memcpy(ctx, l->device_id, SB_LINK_ID_HEX);
    ctx[SB_LINK_ID_HEX] = 0x00u;
    unhex(ns_hex, ctx + SB_LINK_ID_HEX + 1u, SB_LINK_NONCE_LEN);
    if (!l->io.random(l->io.ctx, ctx + SB_LINK_ID_HEX + 1u + SB_LINK_NONCE_LEN,
                      SB_LINK_NONCE_LEN) ||
        !derive(l, LABEL_DEVICE_PROOF, proof)) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    sb_link_hex(ctx + SB_LINK_ID_HEX + 1u + SB_LINK_NONCE_LEN, SB_LINK_NONCE_LEN, nd_hex);
    sb_link_hex(proof, sizeof proof, proof_hex);

    sb_json_w_begin(&w, (char *)l->tx, sizeof l->tx);
    sb_json_w_string(&w, "t", "hello");
    sb_json_w_uint(&w, "v", 1u);
    sb_json_w_string(&w, "id", l->device_id);
    sb_json_w_string(&w, "nd", nd_hex);
    sb_json_w_string(&w, "proof", proof_hex);
    sb_json_w_string(&w, "fw", l->fw);
    /* For the server to notice that its numbers clash. Not in the proof. */
    sb_json_w_uint(&w, "last", l->has_handled ? l->handled_msg : 0u);
    n = sb_json_w_finish(&w);
    if (n == 0u) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    l->state = SB_LINK_WELCOME;
    if (!l->io.send_text(l->io.ctx, conn, (const char *)l->tx, n)) {
        link_down(l, SB_LINK_DOWN_SEND_FAILED, SB_LINK_CLOSE_NORMAL, now);
    }
}

static void on_welcome(sb_link_t *l, sb_json_val_t obj, sb_ms_t now)
{
    char proof_hex[2u * SB_LINK_TAG_LEN + 1u];
    uint8_t got[SB_LINK_TAG_LEN];
    uint8_t want[SB_LINK_TAG_LEN];
    bool match;

    if (!f_hex(obj, "proof", proof_hex, 2u * SB_LINK_TAG_LEN)) {
        link_down(l, SB_LINK_DOWN_NOT_VERIFIED, SB_LINK_CLOSE_REFUSED, now);
        return;
    }
    unhex(proof_hex, got, sizeof got);
    if (!derive(l, LABEL_SERVER_PROOF, want)) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    /* Device rule 2: constant time; a wrong proof leads to nothing else. */
    match = sb_link_ct_equal(got, want, sizeof want);
    sb_link_wipe(want, sizeof want);
    if (!match) {
        link_down(l, SB_LINK_DOWN_NOT_VERIFIED, SB_LINK_CLOSE_REFUSED, now);
        return;
    }
    if (!derive(l, LABEL_SESSION_KEY, l->k_s)) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    sb_link_wipe(l->hs_ctx, sizeof l->hs_ctx);
    l->rx_seq = 0;
    l->tx_seq = 0;
    l->state = SB_LINK_SYNCING;
    l->verified_at = now;
    l->deadline = now + SB_LINK_READY_TIMEOUT_MS;
}

/* ---- authenticated messages ----------------------------------------- */

/*
 * Store and acknowledge every handled message that has no unhandled one before
 * it: the flash holds one number, and everything up to it counts as handled.
 */
static void settle(sb_link_t *l, sb_ms_t now)
{
    uint64_t acks[SB_LINK_WAITING_MAX];
    uint32_t conn = l->conn;
    unsigned done = 0;
    unsigned i;

    while (done < l->waiting_count && l->waiting[done].done) {
        done++;
    }
    if (done == 0u) {
        return;
    }
    if (!l->io.store_last_msg(l->io.ctx, l->waiting[done - 1u].msg)) {
        l->store_again_at = now + SB_LINK_STORE_RETRY_MS; /* and no ack until then */
        return;
    }
    l->store_again_at = 0;
    l->has_handled = true;
    l->handled_msg = l->waiting[done - 1u].msg;
    for (i = 0; i < done; i++) {
        acks[i] = l->waiting[i].msg;
    }
    l->waiting_count = (uint8_t)(l->waiting_count - done);
    memmove(l->waiting, l->waiting + done, l->waiting_count * sizeof l->waiting[0]);
    /* Without a connection there is no ack now. The server sends the message
     * again on the next one, and on_reliable answers it. */
    for (i = 0; i < done && l->conn == conn && l->state >= SB_LINK_SYNCING; i++) {
        (void)send_ack(l, acks[i], now);
    }
}

void sb_link_handled(sb_link_t *l, uint64_t msg, sb_ms_t now)
{
    unsigned i;

    if (l == NULL) {
        return;
    }
    note_time(l, now);
    for (i = 0; i < l->waiting_count; i++) {
        if (l->waiting[i].msg == msg && !l->waiting[i].done) {
            l->waiting[i].done = true;
            settle(l, now);
            return;
        }
    }
}

/* Section 6. msg is the number of the sale.paid or alert in l->rx_msg. */
static void on_reliable(sb_link_t *l, uint64_t msg, sb_ms_t now)
{
    unsigned i;

    if (l->has_handled && msg <= l->handled_msg) {
        /* Handled and stored: acknowledge again, otherwise ignore. */
        l->stat_duplicates++;
        (void)send_ack(l, msg, now);
        return;
    }
    /* Its place in the list. The server sends in the order of the numbers. */
    for (i = l->waiting_count; i > 0u && l->waiting[i - 1u].msg >= msg; i--) {
        if (l->waiting[i - 1u].msg == msg) {
            l->stat_duplicates++; /* still being announced: no ack before the end */
            return;
        }
    }
    if (l->waiting_count >= SB_LINK_WAITING_MAX) {
        /* No room. It must not be passed over, or a later number would cover
         * it: end the connection, and the server sends it again on the next. */
        link_down(l, SB_LINK_DOWN_BEHIND, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    memmove(l->waiting + i + 1u, l->waiting + i,
            (size_t)(l->waiting_count - i) * sizeof l->waiting[0]);
    l->waiting[i].msg = msg;
    l->waiting[i].done = false;
    l->waiting_count++;
    l->io.deliver(l->io.ctx, &l->rx_msg);
}

static void on_ready(sb_link_t *l, sb_ms_t now)
{
    uint32_t conn = l->conn;
    sb_link_status_t st;
    size_t n = 0;

    l->cfg = l->rx_msg.u.ready.cfg;
    l->has_cfg = true;
    l->state = SB_LINK_READY;
    l->next_status_at = now + SB_LINK_STATUS_INTERVAL_MS;
    l->io.deliver(l->io.ctx, &l->rx_msg);

    /* Section 5.1: a status report once after "ready". */
    if (l->conn != conn || l->state != SB_LINK_READY || l->io.get_status == NULL) {
        return;
    }
    memset(&st, 0, sizeof st);
    if (l->io.get_status(l->io.ctx, &st) && build_status(l, &st, &n)) {
        (void)send_frame(l, n, now);
    }
}

/* ---- events --------------------------------------------------------- */

static bool for_us(const sb_link_t *l, uint32_t conn)
{
    return l != NULL && conn == l->conn && l->state >= SB_LINK_CONNECTING;
}

void sb_link_on_open(sb_link_t *l, uint32_t conn, bool subprotocol_ok, sb_ms_t now)
{
    note_time(l, now);
    if (!for_us(l, conn) || l->state != SB_LINK_CONNECTING) {
        return;
    }
    if (!subprotocol_ok) {
        /* Section 1: the server must select "upisb.v1". */
        link_down(l, SB_LINK_DOWN_NO_SUBPROTOCOL, SB_LINK_CLOSE_PROTOCOL, now);
        return;
    }
    l->state = SB_LINK_CHALLENGE;
    l->deadline = now + SB_LINK_HANDSHAKE_TIMEOUT_MS;
    l->next_ping_at = now + SB_LINK_PING_INTERVAL_MS;
    l->ping_outstanding = false;
}

void sb_link_on_text(sb_link_t *l, uint32_t conn, const uint8_t *data, size_t len, sb_ms_t now)
{
    sb_json_val_t obj;
    sb_json_val_t tv;
    char t[16];

    note_time(l, now);
    if (!for_us(l, conn) || !is_connected(l)) {
        return;
    }
    if (l->state >= SB_LINK_SYNCING) {
        /* Section 4, rule 1: a text frame after the handshake. */
        l->stat_frames_bad++;
        link_down(l, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    if (data == NULL || len == 0u || len > SB_LINK_MAX_HANDSHAKE_TEXT ||
        !sb_json_parse_object(data, len, &obj) || !sb_json_object_get(obj, "t", &tv) ||
        !sb_json_get_string(tv, t, sizeof t, NULL, NULL)) {
        link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    /* Section 3: no other frame is accepted before the handshake completes. */
    if (l->state == SB_LINK_CHALLENGE && strcmp(t, "challenge") == 0) {
        on_challenge(l, obj, now);
    } else if (l->state == SB_LINK_WELCOME && strcmp(t, "welcome") == 0) {
        on_welcome(l, obj, now);
    } else {
        link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED, now);
    }
}

void sb_link_on_binary(sb_link_t *l, uint32_t conn, const uint8_t *data, size_t len, sb_ms_t now)
{
    uint8_t head[HEAD_LEN];
    uint8_t want[SB_LINK_TAG_LEN];
    bool match;
    int kind;

    note_time(l, now);
    if (!for_us(l, conn) || !is_connected(l)) {
        return;
    }
    if (l->state < SB_LINK_SYNCING) {
        /* Section 3: nothing but the handshake texts before it completes. */
        link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    /* Rule 1: frame size. */
    if (data == NULL || len < SB_LINK_MIN_FRAME || len > SB_LINK_MAX_FRAME) {
        l->stat_frames_bad++;
        link_down(l, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    /* Rule 2: the tag, with our own count of frames received. */
    if (l->rx_seq == UINT64_MAX) {
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    head[0] = DIR_SERVER;
    put_be64(head + 1, l->rx_seq);
    if (!l->io.hmac_key(l->io.ctx, l->k_s, head, HEAD_LEN, data + SB_LINK_TAG_LEN,
                        len - SB_LINK_TAG_LEN, want)) {
        sb_link_wipe(want, sizeof want);
        link_down(l, SB_LINK_DOWN_INTERNAL, SB_LINK_CLOSE_NORMAL, now);
        return;
    }
    match = sb_link_ct_equal(data, want, SB_LINK_TAG_LEN);
    sb_link_wipe(want, sizeof want);
    if (!match) {
        l->stat_frames_bad++;
        link_down(l, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG, now);
        return;
    }
    /* Rule 4: one more accepted frame. */
    l->rx_seq++;
    l->stat_frames_ok++;
    if (l->state == SB_LINK_SYNCING) {
        l->deadline = now + SB_LINK_READY_TIMEOUT_MS;
    }

    /* Rule 3: only now look inside. */
    kind = sb_link_parse_server_message(data + SB_LINK_TAG_LEN, len - SB_LINK_TAG_LEN,
                                        &l->rx_msg);
    if (kind < 0) {
        link_down(l, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED, now);
        return;
    }
    if (kind == 0) {
        return; /* an unknown type: ignored */
    }
    switch (l->rx_msg.type) {
    case SB_LINK_MSG_READY:
        on_ready(l, now);
        break;
    case SB_LINK_MSG_SALE_PAID:
        on_reliable(l, l->rx_msg.u.sale_paid.msg, now);
        break;
    case SB_LINK_MSG_ALERT:
        on_reliable(l, l->rx_msg.u.alert.msg, now);
        break;
    case SB_LINK_MSG_SALE_QR:
    case SB_LINK_MSG_SALE_REJECTED:
    case SB_LINK_MSG_SALE_CLOSED:
    case SB_LINK_MSG_OTA_OFFER:
    default:
        l->io.deliver(l->io.ctx, &l->rx_msg);
        break;
    }
}

void sb_link_on_pong(sb_link_t *l, uint32_t conn, sb_ms_t now)
{
    note_time(l, now);
    if (!for_us(l, conn) || !is_connected(l)) {
        return;
    }
    l->ping_outstanding = false;
}

void sb_link_on_closed(sb_link_t *l, uint32_t conn, uint16_t code, sb_ms_t now)
{
    sb_link_down_t why = SB_LINK_DOWN_CLOSED;

    note_time(l, now);
    if (!for_us(l, conn)) {
        return;
    }
    /* Section 8. Every other code: reconnect with back-off. */
    if (code == SB_LINK_CLOSE_REFUSED) {
        why = SB_LINK_DOWN_NOT_REGISTERED;
    } else if (code == SB_LINK_CLOSE_RATE) {
        why = SB_LINK_DOWN_RATE_LIMITED;
    } else if (code == SB_LINK_CLOSE_REPLACED) {
        why = SB_LINK_DOWN_REPLACED;
    }
    link_down(l, why, 0, now); /* already closed: nothing to send */
}

void sb_link_tick(sb_link_t *l, sb_ms_t now)
{
    if (l == NULL) {
        return;
    }
    note_time(l, now);
    if (l->store_again_at != 0u && now >= l->store_again_at) {
        settle(l, now);
    }
    switch (l->state) {
    case SB_LINK_STOPPED:
        return;
    case SB_LINK_WAITING:
        if (now >= l->deadline) {
            start_connect(l, now);
        }
        return;
    case SB_LINK_CONNECTING:
        if (now >= l->deadline) {
            link_down(l, SB_LINK_DOWN_CONNECT_TIMEOUT, SB_LINK_CLOSE_NORMAL, now);
        }
        return;
    case SB_LINK_CHALLENGE:
    case SB_LINK_WELCOME:
        if (now >= l->deadline) {
            link_down(l, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_HS_TIMEOUT, now);
            return;
        }
        break;
    case SB_LINK_SYNCING:
        if (now >= l->deadline) {
            link_down(l, SB_LINK_DOWN_NO_READY, SB_LINK_CLOSE_NORMAL, now);
            return;
        }
        break;
    case SB_LINK_READY:
    default:
        break;
    }

    /* Section 7: a ping every 20 s; no pong within 10 s ends the connection. */
    if (l->ping_outstanding) {
        if (now >= l->pong_deadline) {
            link_down(l, SB_LINK_DOWN_NO_PONG, SB_LINK_CLOSE_NORMAL, now);
            return;
        }
    } else if (now >= l->next_ping_at) {
        l->ping_outstanding = true;
        l->pong_deadline = now + SB_LINK_PONG_TIMEOUT_MS;
        l->next_ping_at = now + SB_LINK_PING_INTERVAL_MS;
        l->io.send_ping(l->io.ctx, l->conn);
    }

    /* Section 5.1: a status report every 5 minutes. */
    if (l->state == SB_LINK_READY && now >= l->next_status_at) {
        sb_link_status_t st;
        size_t n = 0;

        l->next_status_at = now + SB_LINK_STATUS_INTERVAL_MS;
        memset(&st, 0, sizeof st);
        if (l->io.get_status != NULL && l->io.get_status(l->io.ctx, &st) &&
            build_status(l, &st, &n)) {
            (void)send_frame(l, n, now);
        }
    }
}

/* ---- life cycle ----------------------------------------------------- */

static bool fw_ok(const char *fw)
{
    size_t n;
    size_t i;

    if (fw == NULL) {
        return false;
    }
    n = strlen(fw);
    if (n == 0u || n > SB_LINK_NAME_CHARS) {
        return false;
    }
    for (i = 0; i < n; i++) {
        if (fw[i] < 0x20 || fw[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

bool sb_link_init(sb_link_t *l, const sb_link_io_t *io, const sb_link_config_t *cfg)
{
    if (l == NULL) {
        return false;
    }
    memset(l, 0, sizeof *l);
    l->state = SB_LINK_STOPPED;
    if (io == NULL || cfg == NULL || io->hmac_dev == NULL || io->hmac_key == NULL ||
        io->random == NULL || io->store_last_msg == NULL || io->connect == NULL ||
        io->send_text == NULL || io->send_binary == NULL || io->send_ping == NULL ||
        io->close == NULL || io->schedule_reconnect == NULL || io->deliver == NULL ||
        !sb_link_is_hex(cfg->device_id, SB_LINK_ID_HEX) || !fw_ok(cfg->fw_version)) {
        return false;
    }
    l->io = *io;
    memcpy(l->device_id, cfg->device_id, SB_LINK_ID_HEX + 1u);
    memcpy(l->fw, cfg->fw_version, strlen(cfg->fw_version) + 1u);
    l->has_handled = cfg->has_last_msg;
    l->handled_msg = cfg->has_last_msg ? cfg->last_msg : 0u;
    l->cfg.min = SB_PAISE_DEFAULT_MIN;
    l->cfg.max = SB_PAISE_DEFAULT_MAX;
    l->cfg.lang = SB_LANG_MODE_EN;
    return true;
}

void sb_link_start(sb_link_t *l, sb_ms_t now)
{
    if (l == NULL || l->io.connect == NULL || l->state != SB_LINK_STOPPED) {
        return;
    }
    l->backoff_step = 0;
    note_time(l, now);
    start_connect(l, now);
}

void sb_link_stop(sb_link_t *l)
{
    uint32_t conn;
    bool open;

    if (l == NULL || l->io.close == NULL) {
        return;
    }
    conn = l->conn;
    open = l->state >= SB_LINK_CONNECTING;
    wipe_session(l);
    l->state = SB_LINK_STOPPED;
    if (open) {
        l->io.close(l->io.ctx, conn, SB_LINK_CLOSE_NORMAL);
    }
}

sb_link_state_t sb_link_state(const sb_link_t *l)
{
    return l == NULL ? SB_LINK_STOPPED : l->state;
}

bool sb_link_is_ready(const sb_link_t *l)
{
    return l != NULL && l->state == SB_LINK_READY;
}

unsigned sb_link_waiting(const sb_link_t *l)
{
    return l == NULL ? 0u : l->waiting_count;
}

const sb_link_cfg_t *sb_link_cfg(const sb_link_t *l)
{
    return (l != NULL && l->has_cfg) ? &l->cfg : NULL;
}
