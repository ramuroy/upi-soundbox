/*
 * fuzz_text.c - targets that read text from the network:
 *
 *   json   the JSON reader and writer (sb_json)
 *   msg    the payload of a server frame (sb_link_parse_server_message)
 *   form   the Wi-Fi form a phone posts, and the page that shows the names of
 *          strangers' networks (sb_setup)
 *
 * Whether a text is accepted that should not be is the business of
 * diff_wire.py, which compares with the Python side. Here: no access outside
 * a buffer, and whatever is accepted keeps the promises of the headers.
 *
 * Findings that can be passed over with -k:
 *   uint-max  sb_json_get_uint returns more than its limit when that is below 9
 */
#include "fuzz.h"
#include "messages.h"
#include "protocol_vectors.h"

#include "sb_json.h"
#include "sb_link.h"
#include "sb_setup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- json ------------------------------------------------------------ */

static const char *const ASKED[] = { "t",   "msg", "sale", "ref",   "amount", "late", "age",
                                     "cfg", "min", "max",  "lang",  "payee",  "time", "x1",
                                     "",    "a" };
#define ASKED_COUNT (sizeof ASKED / sizeof ASKED[0])

static void check_string(sb_json_val_t v, size_t cap)
{
    char *out = malloc(cap > 0u ? cap : 1u);
    size_t bytes = 12345;
    size_t chars = 12345;
    size_t again = 0;

    if (out == NULL) {
        return;
    }
    memset(out, 'Z', cap > 0u ? cap : 1u);
    if (sb_json_get_string(v, out, cap, &bytes, &chars)) {
        FZ_CHECK(bytes < cap, "%zu bytes and the NUL do not fit in %zu", bytes, cap);
        FZ_CHECK(strlen(out) == bytes, "length %zu, but strlen is %zu", bytes, strlen(out));
        FZ_CHECK(sb_json_utf8_valid(out, bytes, &again), "a string that is not UTF-8 came out");
        FZ_CHECK(again == chars && chars <= bytes, "%zu or %zu characters?", chars, again);
        if (bytes < 700u) { /* what is read can be written, and reads the same */
            static char doc[4400];
            static char back[701];
            sb_json_writer_t w;
            sb_json_val_t root;
            sb_json_val_t field;
            size_t n;

            sb_json_w_begin(&w, doc, sizeof doc);
            sb_json_w_string(&w, "k", out);
            n = sb_json_w_finish(&w);
            FZ_CHECK(n > 0u && n == strlen(doc), "the writer refused a good string");
            FZ_CHECK(sb_json_parse_object((const uint8_t *)doc, n, &root) &&
                         sb_json_object_get(root, "k", &field) &&
                         sb_json_get_string(field, back, sizeof back, NULL, NULL) &&
                         strcmp(back, out) == 0,
                     "a string does not survive writing and reading");
        }
    } else if (cap > 0u) {
        FZ_CHECK(out[0] == '\0', "a refused string left something behind");
    }
    free(out);
}

static void check_value(sb_json_val_t v, bool checked)
{
    static const size_t caps[] = { 0, 1, 4, 17, 33, 129, 513, 5000 };
    static const uint64_t most[] = { 0, 1, 4294967295u, UINT64_C(99999999999), UINT64_MAX };
    sb_json_type_t type = sb_json_type(v);
    uint64_t u = 0;
    bool b = false;
    size_t i;

    for (i = 0; i < sizeof caps / sizeof caps[0]; i++) {
        check_string(v, caps[i]);
    }
    for (i = 0; i < sizeof most / sizeof most[0]; i++) {
        if (sb_json_get_uint(v, most[i], &u)) {
            FZ_CHECK(type == SB_JSON_NUMBER, "a number read from a value of type %d", (int)type);
            FZ_CHECK((u <= most[i] && u <= SB_JSON_MAX_UINT) ||
                         (most[i] < 9u && fz_known("uint-max")),
                     "%llu, but the limit is %llu", (unsigned long long)u,
                     (unsigned long long)most[i]);
        }
    }
    if (sb_json_get_bool(v, &b)) {
        FZ_CHECK(!checked || type == (b ? SB_JSON_TRUE : SB_JSON_FALSE), "true or false?");
    }
}

static void run_json(const uint8_t *data, size_t len)
{
    sb_json_val_t root = { NULL, 77 };
    sb_json_val_t v;
    sb_json_val_t inner;
    bool good = sb_json_parse_object(data, len, &root);
    size_t i;
    size_t k;

    if (!good) {
        FZ_CHECK(root.p == NULL && root.len == 0u, "a refused text left a root");
        /* The getters promise to stay inside a text that was never checked. */
        root.p = data;
        root.len = len;
        check_value(root, false);
    } else {
        FZ_CHECK(root.p >= data && root.len <= len && root.p + root.len <= data + len,
                 "the root is not inside the text");
        FZ_CHECK(sb_json_type(root) == SB_JSON_OBJECT, "the root is no object");
    }
    for (i = 0; i < ASKED_COUNT; i++) {
        if (!sb_json_object_get(root, ASKED[i], &v)) {
            continue;
        }
        FZ_CHECK(v.p >= data && v.p + v.len <= data + len, "a value outside the text");
        FZ_CHECK(!good || sb_json_type(v) != SB_JSON_INVALID, "a value of no type");
        check_value(v, good);
        for (k = 0; k < ASKED_COUNT; k++) {
            if (sb_json_object_get(v, ASKED[k], &inner)) {
                FZ_CHECK(inner.p >= v.p && inner.p + inner.len <= v.p + v.len,
                         "a member outside its object");
                check_value(inner, good);
            }
        }
    }
}

static void seed_messages(void)
{
    size_t i;

    for (i = 0; i < PV_FRAME_COUNT; i++) {
        fz_seed(PV_FRAMES[i].payload, PV_FRAMES[i].payload_len);
    }
    for (i = 0; i < MSG_SERVER_COUNT; i++) {
        fz_seed_text(MSG_SERVER[i]);
    }
    for (i = 0; i < MSG_DEVICE_COUNT; i++) {
        fz_seed_text(MSG_DEVICE[i]);
    }
    for (i = 0; i < MSG_ODD_COUNT; i++) {
        fz_seed_text(MSG_ODD[i]);
    }
}

/* ---- msg ------------------------------------------------------------- */

static void check_text(const char *s, size_t size, size_t max_chars, bool may_be_empty,
                       const char *what)
{
    size_t n = fz_strnlen(s, size);
    size_t chars = 0;

    FZ_CHECK(n < size, "%s has no end", what);
    FZ_CHECK(n > 0u || may_be_empty, "%s is empty", what);
    FZ_CHECK(sb_json_utf8_valid(s, n, &chars), "%s is not UTF-8", what);
    FZ_CHECK(chars <= max_chars, "%s has %zu characters", what, chars);
}

static void check_amount(sb_paise_t v, sb_paise_t least, const char *what)
{
    FZ_CHECK(v >= least && v <= SB_PAISE_HARD_MAX, "%s is %llu", what, (unsigned long long)v);
}

static void check_sale(const sb_link_sale_t *s)
{
    check_text(s->sale, sizeof s->sale, SB_LINK_SALE_ID_CHARS, false, "sale");
    FZ_CHECK(sb_link_is_hex(s->ref, 16), "ref is not 16 hex characters");
    check_amount(s->amount, 1, "amount");
    check_text(s->upi, sizeof s->upi, SB_LINK_UPI_BYTES, false, "upi");
    FZ_CHECK(s->upi_len == strlen(s->upi) && s->upi_len <= SB_LINK_UPI_BYTES &&
                 strncmp(s->upi, "upi://", 6) == 0,
             "upi: length %zu", s->upi_len);
}

/* Everything the parser promises about a message it accepts (sb_link.h,
 * "Field rules"; protocol.md section 5.2). */
static void check_message(const sb_link_msg_t *m)
{
    switch (m->type) {
    case SB_LINK_MSG_READY:
        check_text(m->u.ready.cfg.payee, sizeof m->u.ready.cfg.payee, SB_LINK_NAME_CHARS, true,
                   "payee");
        check_amount(m->u.ready.cfg.min, 1, "min");
        check_amount(m->u.ready.cfg.max, m->u.ready.cfg.min, "max");
        FZ_CHECK((unsigned)m->u.ready.cfg.lang <= (unsigned)SB_LANG_MODE_EN_HI, "lang");
        if (m->u.ready.has_sale) {
            check_sale(&m->u.ready.sale);
        }
        break;
    case SB_LINK_MSG_SALE_QR: check_sale(&m->u.sale_qr); break;
    case SB_LINK_MSG_SALE_REJECTED:
        FZ_CHECK(sb_link_is_hex(m->u.sale_rejected.ref, 16), "ref");
        FZ_CHECK((unsigned)m->u.sale_rejected.code <= (unsigned)SB_LINK_REJECT_RATE, "code");
        break;
    case SB_LINK_MSG_SALE_CLOSED:
        check_text(m->u.sale_closed.sale, sizeof m->u.sale_closed.sale, SB_LINK_SALE_ID_CHARS,
                   false, "sale");
        FZ_CHECK((unsigned)m->u.sale_closed.reason <= (unsigned)SB_LINK_CLOSED_FAILED, "reason");
        break;
    case SB_LINK_MSG_SALE_PAID:
        check_text(m->u.sale_paid.sale, sizeof m->u.sale_paid.sale, SB_LINK_SALE_ID_CHARS, false,
                   "sale");
        FZ_CHECK(sb_link_is_hex(m->u.sale_paid.ref, 16), "ref");
        check_amount(m->u.sale_paid.amount, 1, "amount");
        if (m->u.sale_paid.has_payer) {
            check_text(m->u.sale_paid.payer, sizeof m->u.sale_paid.payer, SB_LINK_NAME_CHARS,
                       true, "payer");
        }
        break;
    case SB_LINK_MSG_ALERT:
        FZ_CHECK((unsigned)m->u.alert.code <= (unsigned)SB_LINK_ALERT_ORPHAN, "code");
        check_amount(m->u.alert.amount, 0, "amount");
        break;
    case SB_LINK_MSG_OTA_OFFER:
        check_text(m->u.ota_offer.version, sizeof m->u.ota_offer.version, SB_LINK_NAME_CHARS,
                   false, "version");
        check_text(m->u.ota_offer.url, sizeof m->u.ota_offer.url, SB_LINK_URL_BYTES, false,
                   "url");
        FZ_CHECK(strncmp(m->u.ota_offer.url, "https://", 8) == 0 && m->u.ota_offer.size > 0u,
                 "ota.offer");
        break;
    default: fz_fail(__FILE__, __LINE__, "a message of type %d", (int)m->type);
    }
}

static void run_msg(const uint8_t *data, size_t len)
{
    static sb_link_msg_t a;
    static sb_link_msg_t b;
    static char sa[MSG_STORY_SIZE];
    static char sb[MSG_STORY_SIZE];
    int ra;
    int rb;

    /* Two different backgrounds: a field that is used but was never written
     * shows as a difference (gcc has no MemorySanitizer). */
    memset(&a, 0xA5, sizeof a);
    memset(&b, 0x5A, sizeof b);
    ra = sb_link_parse_server_message(data, len, &a);
    rb = sb_link_parse_server_message(data, len, &b);
    FZ_CHECK(ra == rb, "%d the first time, %d the second", ra, rb);
    FZ_CHECK(ra >= -1 && ra <= 1, "result %d", ra);
    if (ra != 1) {
        return;
    }
    check_message(&a);
    FZ_CHECK(a.type == b.type, "two types for one message");
    msg_story(sa, sizeof sa, &a);
    msg_story(sb, sizeof sb, &b);
    fz_say("%s", sa);
    FZ_CHECK(strcmp(sa, sb) == 0, "a field was not written: \"%s\" and \"%s\"", sa, sb);
}

/* ---- form ------------------------------------------------------------ */

typedef struct {
    size_t bytes;
    size_t tags;   /* "<" */
    size_t quotes; /* '"' */
    size_t stop_after;
} page_t;

static bool take_page(void *ctx, const char *text, size_t len)
{
    page_t *p = ctx;
    size_t i;

    for (i = 0; i < len; i++) {
        p->tags += text[i] == '<' ? 1u : 0u;
        p->quotes += text[i] == '"' ? 1u : 0u;
        FZ_CHECK((unsigned char)text[i] >= 0x20u, "a control character in the page");
    }
    p->bytes += len;
    return p->bytes < p->stop_after;
}

static size_t url_encode(char *out, const char *s)
{
    size_t n = 0;

    for (; *s != '\0'; s++) {
        n += (size_t)sprintf(out + n, "%%%02X", (unsigned)(unsigned char)*s);
    }
    return n;
}

static void check_page(const sb_setup_t *s, fz_in_t *in)
{
    static sb_setup_net_t net[3];
    page_t odd = { 0, 0, 0, SIZE_MAX };
    page_t plain = { 0, 0, 0, SIZE_MAX };
    page_t cut = { 0, 0, 0, 0 };
    size_t i;

    cut.stop_after = in->n;
    for (i = 0; i < 3u; i++) {
        memset(&net[i], 0, sizeof net[i]);
        (void)fz_take(in, net[i].ssid, SB_SETUP_SSID_BYTES);
        net[i].rssi_dbm = (int8_t)-60;
        net[i].open = (i & 1u) != 0u;
    }
    FZ_CHECK(sb_setup_page(s, net, 3, take_page, &odd), "the page was not finished");
    for (i = 0; i < 3u; i++) {
        memset(net[i].ssid, 'n', strlen(net[i].ssid));
    }
    FZ_CHECK(sb_setup_page(s, net, 3, take_page, &plain), "the page was not finished");
    FZ_CHECK(odd.tags == plain.tags && odd.quotes == plain.quotes,
             "a network name changed the page: %zu tags for %zu, %zu quotes for %zu", odd.tags,
             plain.tags, odd.quotes, plain.quotes);
    (void)sb_setup_page(s, net, 3, take_page, &cut); /* a phone that hangs up */
}

static void run_form(const uint8_t *data, size_t len)
{
    /* The token made of random bytes 0 is one symbol sixteen times: the seeds
     * and the mutations can know it. */
    static const uint8_t random[SB_SETUP_RANDOM_BYTES] = { 0 };
    static const sb_setup_form_t none;
    fz_in_t in = { data, len, 0 };
    sb_setup_t s;
    sb_setup_form_t form;
    sb_setup_form_t again;

    sb_setup_open(&s, "00112233aabbccdd", random, true, 5);
    memset(&form, 0x5A, sizeof form);
    if (sb_setup_parse_form(&s, (const char *)data, len, &form)) {
        static char body[1100];
        size_t name = fz_strnlen(form.ssid, sizeof form.ssid);
        size_t pass = fz_strnlen(form.pass, sizeof form.pass);
        size_t n;

        fz_say("accepted: \"%s\", a password of %zu bytes", form.ssid, pass);
        FZ_CHECK(name >= 1u && name <= SB_SETUP_SSID_BYTES, "a name of %zu bytes", name);
        FZ_CHECK(pass == 0u || (pass >= 8u && pass <= SB_SETUP_PASS_BYTES),
                 "a password of %zu bytes", pass);
        n = (size_t)sprintf(body, "k=%s&p=", s.token);
        n += url_encode(body + n, form.pass);
        n += (size_t)sprintf(body + n, "&s=");
        n += url_encode(body + n, form.ssid);
        FZ_CHECK(sb_setup_parse_form(&s, body, n, &again) &&
                     strcmp(again.ssid, form.ssid) == 0 && strcmp(again.pass, form.pass) == 0,
                 "an accepted form does not come back the same");
        body[2] = body[2] == 'a' ? 'b' : 'a';
        FZ_CHECK(!sb_setup_parse_form(&s, body, n, &again), "a wrong token was accepted");
        FZ_CHECK(memcmp(&again, &none, sizeof again) == 0, "a refused form was kept");
    } else {
        FZ_CHECK(memcmp(&form, &none, sizeof form) == 0, "a refused form was kept");
    }
    check_page(&s, &in);
}

static void seed_form(void)
{
    fz_seed_text("k=aaaaaaaaaaaaaaaa&s=Shop&p=password1");
    fz_seed_text("s=Shop+Wi-Fi%20%C3%A9&p=&k=aaaaaaaaaaaaaaaa");
    fz_seed_text("s=0123456789abcdef0123456789abcdef&k=aaaaaaaaaaaaaaaa&"
                 "p=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    fz_seed_text("s=a&p=0123456789012345678901234567890123456789012345678901234567890zz&"
                 "k=aaaaaaaaaaaaaaaa");
    fz_seed_text("s=%3Cscript%3E&p=%00%0a&k=aaaaaaaaaaaaaaaa&x=1");
    fz_seed_text("<img src=x onerror=\"alert('1')\">&amp;\n\r\t");
}

/* ---- the table ------------------------------------------------------- */

const fz_target_t fz_text_targets[] = {
    { "json", "the JSON reader and writer", FZ_JSON, 4200, seed_messages, run_json },
    { "msg", "the payload of a server frame", FZ_JSON, 4200, seed_messages, run_msg },
    { "form", "the Wi-Fi form and the page with network names", FZ_BYTES, 1100, seed_form,
      run_form },
    { NULL, NULL, FZ_BYTES, 0, NULL, NULL }
};
