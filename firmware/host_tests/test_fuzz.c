/*
 * test_fuzz.c - random and mutated input, run under the sanitizers.
 *
 * Part 1 feeds the JSON reader and the server-message parser.
 * Part 2 feeds the link state machine with frames and events of every kind,
 * with the sale state machine and the announcements wired behind it as on the
 * device, and checks
 * after every step that:
 *
 *   - nothing is delivered unless the frame being fed is authentic (right
 *     session key, right counter value, untouched);
 *   - a frame that is not authentic closes the connection with 4403 (or
 *     4400 for a wrong size) and changes nothing else;
 *   - an authentic frame is never refused as a bad tag (the two counters
 *     never drift apart), and every frame the device sends is accepted by
 *     the simulated server with its own counter;
 *   - a reliable message is delivered at most once between two power cuts;
 *   - its number is stored and acknowledged only after the speaker has played
 *     it to the end, or a key has confirmed it on the screen. Sounds end late,
 *     fail and are cut short, and the power goes at any moment;
 *   - a payment is announced only while an authentic sale.paid is being
 *     delivered, with the amount of that message, and never with an amount
 *     other than the one the device asked for;
 *   - the link and the sale machine are always in a defined state, the
 *     session key is zero whenever there is no session, and a cooperative
 *     server can always bring the link back to READY.
 *
 * Size: SB_FUZZ_ITERS (default 300000) documents for part 1 and five times
 * as many steps for part 2. About one step in six feeds a frame, so the
 * default run feeds some 250 000 frames to the link.
 * Seed: SB_FUZZ_SEED (default fixed, so a failure can be repeated).
 */
#include "link_harness.h"
#include "sb_announce.h"
#include "sb_sale.h"
#include "sb_test.h"

#include <stdlib.h>

/* ---- random numbers -------------------------------------------------- */

static uint64_t g_rng = 1;

static uint64_t rnd64(void)
{
    /* xorshift64* */
    g_rng ^= g_rng >> 12;
    g_rng ^= g_rng << 25;
    g_rng ^= g_rng >> 27;
    return g_rng * UINT64_C(2685821657736338717);
}

static uint32_t rnd(uint32_t n) /* 0 .. n-1 */
{
    return n == 0u ? 0u : (uint32_t)((rnd64() >> 16) % n);
}

static bool chance(uint32_t percent)
{
    return rnd(100) < percent;
}

static unsigned long env_ul(const char *name, unsigned long def)
{
    const char *s = getenv(name);
    char *end = NULL;
    unsigned long v;

    if (s == NULL || *s == '\0') {
        return def;
    }
    v = strtoul(s, &end, 10);
    return (end == NULL || *end != '\0' || v == 0ul) ? def : v;
}

/* ---- failures -------------------------------------------------------- */

static unsigned long g_violations;
static unsigned long g_iter;
static const char *g_step = "";

static void violation(const char *what)
{
    g_violations++;
    if (g_violations <= 10ul) {
        printf("  at iteration %lu, step \"%s\":\n", g_iter, g_step);
        SB_FAIL(what);
    }
}

/* ---- mutation -------------------------------------------------------- */

static const char JSON_BYTES[] = "{}[]\",:\\ \n\t0123456789.eE-+tfnu/";

/* Change buf in 1 to 4 ways. Returns the new length (at most cap). */
static size_t mutate(uint8_t *buf, size_t len, size_t cap)
{
    uint32_t k = 1u + rnd(4);

    while (k-- > 0u) {
        uint32_t what = rnd(9);
        size_t at = len == 0u ? 0u : rnd((uint32_t)len);

        switch (what) {
        case 0: /* flip one bit */
            if (len > 0u) {
                buf[at] ^= (uint8_t)(1u << rnd(8));
            }
            break;
        case 1: /* any byte */
            if (len > 0u) {
                buf[at] = (uint8_t)rnd(256);
            }
            break;
        case 2: /* a byte that means something in JSON */
            if (len > 0u) {
                buf[at] = (uint8_t)JSON_BYTES[rnd((uint32_t)sizeof JSON_BYTES - 1u)];
            }
            break;
        case 3: /* insert */
            if (len < cap) {
                memmove(buf + at + 1u, buf + at, len - at);
                buf[at] = chance(50) ? (uint8_t)rnd(256)
                                     : (uint8_t)JSON_BYTES[rnd((uint32_t)sizeof JSON_BYTES - 1u)];
                len++;
            }
            break;
        case 4: /* delete */
            if (len > 0u) {
                memmove(buf + at, buf + at + 1u, len - at - 1u);
                len--;
            }
            break;
        case 5: /* cut the end off */
            len = at;
            break;
        case 6: { /* repeat a piece */
            size_t n = len == 0u ? 0u : 1u + rnd((uint32_t)(len - at));
            if (n > 0u && len + n <= cap) {
                memmove(buf + at + n, buf + at, len - at);
                len += n;
            }
            break;
        }
        case 7: /* change a digit */
            if (len > 0u) {
                size_t i;
                for (i = 0; i < len; i++) {
                    size_t j = (at + i) % len;
                    if (buf[j] >= '0' && buf[j] <= '9') {
                        buf[j] = (uint8_t)('0' + rnd(10));
                        break;
                    }
                }
            }
            break;
        default: /* a high byte, to break UTF-8 */
            if (len > 0u) {
                buf[at] = (uint8_t)(0x80u + rnd(128));
            }
            break;
        }
    }
    return len;
}

/* ---- valid server messages ------------------------------------------ */

#define SHA64 "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"
#define UPI_OK "upi://pay?pa=mock@upisb.invalid&pn=Test%20Shop&am=1.00&cu=INR"

static const char *const CORPUS[] = {
    H_READY_NO_SALE,
    "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"\\u0926\\u0941\\u0915\\u093e\\u0928\","
    "\"min\":100,\"max\":10000000,\"ttl\":300,\"lang\":\"hi\"},\"sale\":{\"sale\":\"s_1\","
    "\"ref\":\"00112233aabbccdd\",\"amount\":12550,\"upi\":\"upi://pay?pa=a@b&am=125.50\",\"ttl\":120}}",
    "{\"t\":\"sale.qr\",\"ref\":\"00112233aabbccdd\",\"sale\":\"s_1\",\"amount\":12550,"
    "\"upi\":\"" UPI_OK "\",\"ttl\":300}",
    "{\"t\":\"sale.rejected\",\"ref\":\"00112233aabbccdd\",\"code\":\"busy\"}",
    "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\"}",
    "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"unknown\"}",
    "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Shop\",\"min\":100,\"max\":10000000,"
    "\"ttl\":300,\"lang\":\"en\",\"test\":true},\"sale\":null,\"closed\":{\"sale\":\"s_1\","
    "\"reason\":\"expired\"}}",
    "{\"t\":\"sale.paid\",\"msg\":7,\"sale\":\"s_1\",\"ref\":\"00112233aabbccdd\","
    "\"amount\":12550,\"late\":false,\"age\":1}",
    "{\"t\":\"sale.paid\",\"msg\":9,\"sale\":\"s_2\",\"ref\":\"ffeeddccbbaa9988\","
    "\"amount\":100,\"late\":true,\"age\":4000,\"payer\":\"r***@okbank\"}",
    "{\"t\":\"alert\",\"msg\":8,\"code\":\"mismatch\",\"amount\":5000}",
    "{\"t\":\"ota.offer\",\"version\":\"1.2.3\",\"url\":\"https://example.invalid/fw.bin\","
    "\"sha256\":\"" SHA64 "\",\"size\":1048576}",
    "{\"t\":\"future.type\",\"x\":[1,2,{\"y\":null}],\"z\":true}",
    "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
    "{\"t\":\"welcome\",\"proof\":\"" SHA64 "\"}",
    "{}",
    "{\"a\":{\"b\":{\"c\":{\"d\":{\"e\":{\"f\":{\"g\":{}}}}}}},\"s\":\"\\ud83d\\ude00\\n\\\"\",\"n\":-1.5e+3}",
};
#define CORPUS_N (sizeof CORPUS / sizeof CORPUS[0])

/* ---- part 1: the JSON reader and the message parser ------------------ */

static bool nul_within(const char *s, size_t size)
{
    return memchr(s, 0, size) != NULL;
}

/* What must hold for a message the parser accepted. */
static void check_parsed(const sb_link_msg_t *m)
{
    const sb_link_sale_t *s = NULL;

    switch (m->type) {
    case SB_LINK_MSG_READY:
        if (!nul_within(m->u.ready.cfg.payee, sizeof m->u.ready.cfg.payee) ||
            m->u.ready.cfg.min > m->u.ready.cfg.max ||
            (unsigned)m->u.ready.cfg.lang > (unsigned)SB_LANG_MODE_EN_HI) {
            violation("parser accepted a bad ready.cfg");
        }
        if (m->u.ready.has_sale) {
            s = &m->u.ready.sale;
        }
        break;
    case SB_LINK_MSG_SALE_QR:
        s = &m->u.sale_qr;
        break;
    case SB_LINK_MSG_SALE_REJECTED:
        if (!sb_link_is_hex(m->u.sale_rejected.ref, 16) ||
            (unsigned)m->u.sale_rejected.code > (unsigned)SB_LINK_REJECT_RATE) {
            violation("parser accepted a bad sale.rejected");
        }
        break;
    case SB_LINK_MSG_SALE_CLOSED:
        if (!nul_within(m->u.sale_closed.sale, sizeof m->u.sale_closed.sale) ||
            m->u.sale_closed.sale[0] == '\0' ||
            (unsigned)m->u.sale_closed.reason > (unsigned)SB_LINK_CLOSED_UNKNOWN) {
            violation("parser accepted a bad sale.closed");
        }
        break;
    case SB_LINK_MSG_SALE_PAID:
        if (!sb_link_is_hex(m->u.sale_paid.ref, 16) ||
            !nul_within(m->u.sale_paid.sale, sizeof m->u.sale_paid.sale) ||
            m->u.sale_paid.sale[0] == '\0' ||
            !nul_within(m->u.sale_paid.payer, sizeof m->u.sale_paid.payer) ||
            m->u.sale_paid.amount < 1u || m->u.sale_paid.amount > SB_PAISE_HARD_MAX ||
            m->u.sale_paid.msg < 1u || m->u.sale_paid.msg > SB_JSON_MAX_UINT) {
            violation("parser accepted a bad sale.paid");
        }
        break;
    case SB_LINK_MSG_ALERT:
        if (m->u.alert.amount > SB_PAISE_HARD_MAX || m->u.alert.msg < 1u ||
            m->u.alert.msg > SB_JSON_MAX_UINT ||
            (unsigned)m->u.alert.code > (unsigned)SB_LINK_ALERT_ORPHAN) {
            violation("parser accepted a bad alert");
        }
        break;
    case SB_LINK_MSG_OTA_OFFER:
        if (!nul_within(m->u.ota_offer.version, sizeof m->u.ota_offer.version) ||
            !nul_within(m->u.ota_offer.url, sizeof m->u.ota_offer.url) ||
            strncmp(m->u.ota_offer.url, "https://", 8) != 0 || m->u.ota_offer.size == 0u) {
            violation("parser accepted a bad ota.offer");
        }
        break;
    default:
        violation("parser returned 1 with an unknown type");
        break;
    }
    if (s != NULL) {
        if (!sb_link_is_hex(s->ref, 16) || !nul_within(s->sale, sizeof s->sale) ||
            s->sale[0] == '\0' || s->amount < 1u || s->amount > SB_PAISE_HARD_MAX ||
            s->upi_len < 1u || s->upi_len > SB_LINK_UPI_BYTES || s->upi[s->upi_len] != '\0' ||
            strlen(s->upi) != s->upi_len || strncmp(s->upi, "upi://", 6) != 0) {
            violation("parser accepted a bad open sale");
        }
    }
}

SB_TEST(json_reader_and_message_parser)
{
    static const char *const KEYS[] = { "t", "msg", "amount", "sale", "cfg", "upi", "ref",
                                        "ns", "proof", "late", "x", "a", "s", "n", "" };
    static sb_link_msg_t msg;
    static uint8_t work[6000];
    unsigned long iters = env_ul("SB_FUZZ_ITERS", 300000ul);
    unsigned long n_valid = 0, n_known = 0, n_unknown = 0, n_refused = 0, n_strings = 0;
    unsigned long i;

    g_rng = env_ul("SB_FUZZ_SEED", 20261225ul) * 2u + 1u;
    for (i = 0; i < iters && g_violations == 0ul; i++) {
        size_t len;
        uint8_t *doc;
        sb_json_val_t root, v;
        bool ok;
        bool utf8;
        int kind;
        size_t k;
        uint32_t how = rnd(10);

        g_iter = i;
        g_step = "json";
        if (how == 0u) { /* pure noise */
            len = rnd(400);
            for (k = 0; k < len; k++) {
                work[k] = (uint8_t)rnd(256);
            }
        } else if (how == 1u) { /* noise made of JSON characters */
            len = rnd(300);
            for (k = 0; k < len; k++) {
                work[k] = (uint8_t)JSON_BYTES[rnd((uint32_t)sizeof JSON_BYTES - 1u)];
            }
        } else if (how == 2u) { /* deep nesting */
            size_t depth = rnd(40);
            len = 0;
            for (k = 0; k < depth; k++) {
                if (chance(50)) {
                    memcpy(work + len, "{\"a\":", 5);
                    len += 5u;
                } else {
                    work[len++] = '[';
                }
            }
            work[len++] = '1';
            for (k = 0; k < depth && chance(95); k++) {
                work[len++] = chance(50) ? '}' : ']';
            }
        } else { /* a valid message, usually damaged */
            const char *src = CORPUS[rnd((uint32_t)CORPUS_N)];
            len = strlen(src);
            memcpy(work, src, len);
            if (how == 3u) { /* two glued together */
                const char *more = CORPUS[rnd((uint32_t)CORPUS_N)];
                size_t at = rnd((uint32_t)len + 1u);
                size_t m = strlen(more);
                memcpy(work + at, more, m);
                len = at + m;
            }
            if (how != 4u) {
                len = mutate(work, len, sizeof work);
            }
        }

        /* An exact-size heap copy: one byte read past the end is an error. */
        doc = (uint8_t *)malloc(len == 0u ? 1u : len);
        if (doc == NULL) {
            SB_FAIL("out of memory in the test");
            return;
        }
        memcpy(doc, work, len);

        utf8 = sb_json_utf8_valid((const char *)doc, len, NULL);
        ok = sb_json_parse_object(doc, len, &root);
        if (ok) {
            n_valid++;
            if (!utf8) {
                violation("the reader accepted a document that is not valid UTF-8");
            }
            if (sb_json_type(root) != SB_JSON_OBJECT) {
                violation("the root of an accepted document is not an object");
            }
            for (k = 0; k < sizeof KEYS / sizeof KEYS[0]; k++) {
                if (sb_json_object_get(root, KEYS[k], &v)) {
                    char small[8];
                    char big[1100];
                    uint64_t u = 0;
                    bool b = false;
                    size_t bytes = 0, chars = 0;
                    sb_json_val_t inner;

                    if (v.p < doc || v.len > len || (size_t)(v.p - doc) > len - v.len) {
                        violation("a value lies outside the document");
                        break;
                    }
                    if (sb_json_get_string(v, small, sizeof small, &bytes, NULL) &&
                        (bytes >= sizeof small || strlen(small) != bytes)) {
                        violation("get_string overran a small buffer");
                    }
                    if (sb_json_get_string(v, big, sizeof big, &bytes, &chars)) {
                        n_strings++;
                        if (bytes >= sizeof big || strlen(big) != bytes || chars > bytes ||
                            !sb_json_utf8_valid(big, bytes, NULL)) {
                            violation("get_string gave a bad string");
                        }
                    }
                    if (sb_json_get_uint(v, 1000, &u) && u > 1000u) {
                        violation("get_uint passed its maximum");
                    }
                    if (sb_json_get_uint(v, UINT64_MAX, &u) && u > SB_JSON_MAX_UINT) {
                        violation("get_uint passed 2^53 - 1");
                    }
                    (void)sb_json_get_bool(v, &b);
                    (void)sb_json_object_get(v, "payee", &inner);
                    (void)sb_json_object_get(v, "ref", &inner);
                }
            }
        }

        memset(&msg, 0xA5, sizeof msg);
        kind = sb_link_parse_server_message(doc, len, &msg);
        if (kind == 1) {
            n_known++;
            check_parsed(&msg);
        } else if (kind == 0) {
            n_unknown++;
        } else if (kind == -1) {
            n_refused++;
        } else {
            violation("the parser returned something other than 1, 0 or -1");
        }
        if (kind >= 0 && !ok) {
            violation("the parser accepted what the reader refused");
        }
        free(doc);
    }
    printf("  json: %lu documents: %lu well-formed, %lu known messages, %lu unknown type, "
           "%lu refused, %lu strings read\n",
           i, n_valid, n_known, n_unknown, n_refused, n_strings);
    SB_CHECK_EQ_U(g_violations, 0);
    /* The run reached every outcome, not just "refused". */
    SB_CHECK(n_known > iters / 200ul);
    SB_CHECK(n_unknown > iters / 2000ul);
    SB_CHECK(n_refused > iters / 4ul);
    SB_CHECK(n_valid > n_known);
}

/* ---- part 2: the link, with the sale machine behind it --------------- */

/* A reliable message that was delivered and whose number is not stored yet. */
typedef struct {
    uint64_t msg;
    bool dealt_with; /* heard to the end, confirmed by a key, or without a sound */
} z_open_t;

typedef struct {
    harness_t h;
    sb_sale_t sale;
    sb_announce_t ann;
    bool playing;   /* the speaker */
    bool known;     /* "ready" was delivered since the last start */
    uint64_t flash; /* the note about the sound */

    /* The model. */
    z_open_t open[SB_LINK_WAITING_MAX + 2u];
    size_t open_n;
    uint64_t stored_seen; /* the number in the flash at the last check */
    uint64_t rx_ok;      /* server frames the link must have counted on this connection */
    bool feeding_auth;   /* an authentic frame is being fed right now */
    bool has_max;
    uint64_t max_msg;    /* highest reliable number delivered so far */
    uint64_t next_msg;   /* the server's next fresh number */
    unsigned sale_serial;
    uint32_t challenged_conn; /* the connection the real server challenged */
    sb_sale_state_t prev_sale_state;
    unsigned long paid_said_before; /* at the last check */
    bool server_closed_word;        /* sale.closed or ready delivered since the last check */
    sb_sale_past_t asked[SB_SALE_HISTORY]; /* the sale's memory before the feed */

    /* Statistics. */
    unsigned long delivered, paid_said, alerts_said, repeats, shows;
    unsigned long auth_fed, bad_fed, text_fed, stale_fed, handshakes, recoveries;
    unsigned long link_states[7], sale_states[7];
    unsigned long code_4400, code_4401, code_4403, code_4408, code_1000, code_1002;
    unsigned long dup_acked;
    unsigned long cuts, cut_sounds, unheard, most_open, behind;
} fz_t;

static fz_t Z;

static bool z_live(void)
{
    return Z.h.link.state >= SB_LINK_SYNCING;
}

/* -- the sale's platform -- */

static bool zs_random(void *ctx, uint8_t *out, size_t len)
{
    size_t i;

    (void)ctx;
    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)rnd(256);
    }
    return !chance(1);
}

static bool zs_create(void *ctx, const char *ref, sb_paise_t amount)
{
    (void)ctx;
    return sb_link_send_sale_create(&Z.h.link, ref, amount);
}

static bool zs_cancel(void *ctx, const char *sale)
{
    (void)ctx;
    return sb_link_send_sale_cancel(&Z.h.link, sale);
}

static void zs_show(void *ctx, const sb_sale_view_t *v)
{
    (void)ctx;
    Z.shows++;
    if ((unsigned)v->state > (unsigned)SB_SALE_ERROR || v->upi == NULL || v->payee == NULL ||
        v->upi_len > SB_LINK_UPI_BYTES || !nul_within(v->entry, sizeof v->entry) ||
        !nul_within(v->amount_text, sizeof v->amount_text) ||
        (v->state != SB_SALE_SHOWING && v->upi_len != 0u) ||
        (v->state == SB_SALE_SHOWING && (v->upi_len == 0u || strlen(v->upi) != v->upi_len))) {
        violation("the sale machine showed a view that is not well-formed");
    }
}

static void z_dealt_with(uint64_t msg)
{
    size_t i;

    for (i = 0; i < Z.open_n; i++) {
        if (Z.open[i].msg == msg) {
            Z.open[i].dealt_with = true;
            return;
        }
    }
    /* Twice is fine: a key can confirm it while its sound is still playing. */
    if (!Z.h.has_stored || msg > Z.h.stored_msg) {
        violation("a message was reported as handled that was never delivered");
    }
}

/* The sale is done with it: no sound is needed, or a key confirmed it. */
static void zs_handled(void *ctx, uint64_t msg)
{
    (void)ctx;
    z_dealt_with(msg);
    sb_announce_confirmed(&Z.ann);
    sb_link_handled(&Z.h.link, msg, Z.h.now);
}

/* -- the speaker and the flash behind sb_announce -- */

static bool za_play(void *ctx, const sb_announce_sound_t *sound, sb_announce_limits_t limits)
{
    sb_announce_note_t n;

    (void)ctx;
    (void)limits;
    sb_announce_unpack(Z.flash, &n);
    if (!Z.known && !sound->signal_only && !sound->what.repeat) {
        violation("a payment was announced before the shop's settings were known");
    }
    if (Z.playing || !n.running) {
        violation("a sound started over another one, or without a note in the flash");
    }
    Z.playing = !chance(3);
    return Z.playing;
}

static bool za_note(void *ctx, uint64_t packed)
{
    (void)ctx;
    Z.flash = packed;
    return true;
}

static void za_heard(void *ctx, uint64_t msg)
{
    (void)ctx;
    z_dealt_with(msg);
    sb_sale_heard(&Z.sale, msg);
    sb_link_handled(&Z.h.link, msg, Z.h.now);
}

static void za_unheard(void *ctx, const sb_sale_announce_t *what)
{
    (void)ctx;
    Z.unheard++;
    sb_sale_unheard(&Z.sale, what, Z.h.now);
}

static void z_sounds(void)
{
    if (Z.playing && chance(30)) {
        Z.playing = false;
        sb_announce_done(&Z.ann, chance(90), Z.h.now);
    }
    sb_announce_tick(&Z.ann, Z.h.now);
}

static void zs_announce(void *ctx, const sb_sale_announce_t *a)
{
    const sb_link_msg_t *m = &Z.h.link.rx_msg; /* the message being delivered, if any */
    sb_clip_id_t clips[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;
    size_t i;

    (void)ctx;
    if (a->repeat) {
        Z.repeats++;
        (void)sb_announce_repeat(&Z.ann, a);
        return;
    }
    if (!sb_announce_message(&Z.ann, a)) {
        violation("there was no room for an announcement");
    }
    if (a->kind == SB_SALE_SAY_PAYMENT || a->kind == SB_SALE_SAY_LATE_PAYMENT) {
        Z.paid_said++;
        if (!Z.feeding_auth || m->type != SB_LINK_MSG_SALE_PAID) {
            violation("a payment was announced with no authentic sale.paid being delivered");
            return;
        }
        if (a->amount != m->u.sale_paid.amount) {
            violation("the announced amount is not the amount of the sale.paid");
        }
        if ((a->kind == SB_SALE_SAY_LATE_PAYMENT) != m->u.sale_paid.late) {
            violation("late and on-time payment were mixed up");
        }
        if (a->voice != (m->u.sale_paid.age_s <= 600u)) {
            violation("the 600 s rule was not applied");
        }
        for (i = 0; i < SB_SALE_HISTORY; i++) {
            if (Z.asked[i].ref[0] != '\0' && strcmp(Z.asked[i].ref, m->u.sale_paid.ref) == 0 &&
                Z.asked[i].amount != a->amount) {
                violation("announced an amount other than the one the device asked for");
            }
        }
        if (!sb_sale_announce_clips(a, clips, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) ||
            (a->voice && n < 2u) || (!a->voice && n != 0u)) {
            violation("no clip list for a payment announcement");
        }
    } else if (a->kind == SB_SALE_SAY_ALERT_MISMATCH || a->kind == SB_SALE_SAY_ALERT_ORPHAN) {
        Z.alerts_said++;
        if (!Z.feeding_auth || m->type != SB_LINK_MSG_ALERT || a->speak_amount) {
            violation("an alert was announced with no authentic alert being delivered");
        }
    } else {
        violation("an announcement of a kind that is never announced");
    }
}

/* -- the link's hooks -- */

static void z_on_deliver(harness_t *h, const sb_link_msg_t *m)
{
    uint64_t msg = 0;
    bool reliable = false;

    Z.delivered++;
    if (!Z.feeding_auth) {
        violation("a message was delivered although no authentic frame was being fed");
    }
    if (m->type == SB_LINK_MSG_SALE_PAID) {
        reliable = true;
        msg = m->u.sale_paid.msg;
    } else if (m->type == SB_LINK_MSG_ALERT) {
        reliable = true;
        msg = m->u.alert.msg;
    }
    if (reliable) {
        size_t i;

        for (i = 0; i < Z.open_n; i++) {
            if (Z.open[i].msg == msg) {
                violation("a reliable message was delivered a second time");
            }
        }
        if (h->has_stored && msg <= h->stored_msg) {
            violation("a reliable message was delivered after its number was stored");
        }
        if (Z.open_n < SB_LINK_WAITING_MAX) {
            Z.open[Z.open_n++] = (z_open_t){ msg, false };
        } else {
            violation("more messages are open than the link may hold");
        }
        if (Z.open_n > Z.most_open) {
            Z.most_open = Z.open_n;
        }
        if (!Z.has_max || msg > Z.max_msg) {
            Z.max_msg = msg;
        }
        Z.has_max = true;
    }
    if (m->type == SB_LINK_MSG_SALE_CLOSED || m->type == SB_LINK_MSG_READY) {
        Z.server_closed_word = true;
    }
    if (m->type == SB_LINK_MSG_READY) {
        Z.known = true;
        sb_announce_settings(&Z.ann, m->u.ready.cfg.lang, m->u.ready.cfg.test);
    }
    sb_sale_on_message(&Z.sale, m, h->now);
    /* R1 on the screen: a QR is never shown for another amount. */
    {
        const sb_link_sale_t *q = m->type == SB_LINK_MSG_SALE_QR ? &m->u.sale_qr
                                  : (m->type == SB_LINK_MSG_READY && m->u.ready.has_sale)
                                        ? &m->u.ready.sale
                                        : NULL;
        size_t i;

        if (q != NULL && Z.sale.state == SB_SALE_SHOWING && strcmp(Z.sale.ref, q->ref) == 0) {
            if (q->amount != Z.sale.amount || Z.sale.view.amount != q->amount ||
                Z.sale.view.upi_len != q->upi_len ||
                memcmp(Z.sale.view.upi, q->upi, q->upi_len) != 0) {
                violation("a QR is on the screen that does not match the amount shown");
            }
            for (i = 0; i < SB_SALE_HISTORY; i++) {
                if (Z.asked[i].ref[0] != '\0' && strcmp(Z.asked[i].ref, q->ref) == 0 &&
                    Z.asked[i].amount != q->amount) {
                    violation("a QR was shown for an amount the device did not ask for");
                }
            }
        }
    }
    /* The application may send from inside the callback. */
    if (chance(5)) {
        (void)sb_link_send_ota_result(&h->link, "1.2.3", chance(50), "fuzz");
    }
}

static void z_on_down(harness_t *h)
{
    sb_sale_on_link_down(&Z.sale, h->now);
}

/* -- time -- */

static void z_advance(uint64_t ms)
{
    harness_t *h = &Z.h;
    sb_ms_t target = h->now + ms;

    while (h->now < target) {
        uint64_t step = target - h->now < 250u ? target - h->now : 250u;
        unsigned pings = h->pings;

        h->now += step;
        sb_link_tick(&h->link, h->now);
        sb_sale_tick(&Z.sale, h->now);
        z_sounds();
        if (h->pings != pings && !chance(3)) {
            sb_link_on_pong(&h->link, h->link.conn, h->now);
        }
    }
}

/* -- building server messages that fit the moment -- */

static void rand_ref(char out[17])
{
    static const char HEX[] = "0123456789abcdef";
    int i;

    for (i = 0; i < 16; i++) {
        out[i] = HEX[rnd(16)];
    }
    out[16] = '\0';
}

/* A reference: mostly the one the sale machine is waiting on. */
static void pick_ref(char out[17])
{
    if (Z.sale.ref[0] != '\0' && chance(80)) {
        memcpy(out, Z.sale.ref, 17);
    } else if (chance(50)) {
        const sb_sale_past_t *p = &Z.sale.history[rnd(SB_SALE_HISTORY)];
        if (p->ref[0] != '\0') {
            memcpy(out, p->ref, 17);
        } else {
            rand_ref(out);
        }
    } else {
        rand_ref(out);
    }
}

static sb_paise_t pick_amount(const char *ref)
{
    size_t i;

    if (chance(85)) {
        for (i = 0; i < SB_SALE_HISTORY; i++) {
            if (strcmp(Z.sale.history[i].ref, ref) == 0) {
                return Z.sale.history[i].amount;
            }
        }
    }
    return 100u + rnd(500000);
}

static void pick_sale_id(char *out, size_t cap)
{
    if (Z.sale.sale_id[0] != '\0' && chance(85)) {
        snprintf(out, cap, "%.40s", Z.sale.sale_id);
    } else {
        snprintf(out, cap, "s_%u", ++Z.sale_serial);
    }
}

/* One valid server message. kind < 0 picks one. Returns its length. */
static size_t gen_message(char *out, size_t cap, int kind)
{
    static const char *const REJECT[] = { "amount", "busy", "gateway", "disabled", "rate" };
    static const char *const REASON[] = { "expired", "cancelled", "failed", "unknown" };
    static const char *const LANG[] = { "en", "hi", "en+hi" };
    char ref[17];
    char sid[48];
    uint64_t msg;
    int n;

    if (kind < 0) {
        static const uint8_t W[] = { 0, 0, 1, 2, 2, 2, 2, 3, 4, 4, 5, 5, 5, 5, 5, 6, 7, 8 };
        kind = W[rnd((uint32_t)sizeof W)];
    }
    pick_ref(ref);
    pick_sale_id(sid, sizeof sid);
    /* A reliable number: usually fresh, sometimes one already handled. */
    if (Z.has_max && chance(20)) {
        msg = Z.max_msg - rnd(Z.max_msg > 3u ? 3u : (uint32_t)Z.max_msg);
    } else {
        Z.next_msg += 1u + rnd(3);
        if (Z.has_max && Z.next_msg <= Z.max_msg) {
            Z.next_msg = Z.max_msg + 1u;
        }
        msg = Z.next_msg;
    }
    switch (kind) {
    case 0:
        n = snprintf(out, cap,
                     "{\"t\":\"ready\",\"time\":%u,\"cfg\":{\"payee\":\"Shop %u\",\"min\":100,"
                     "\"max\":%u,\"ttl\":300,\"lang\":\"%s\"%s},\"sale\":null",
                     1798156800u + rnd(100000), rnd(100), chance(80) ? 10000000u : 50000u,
                     LANG[rnd(3)], chance(10) ? ",\"test\":true" : "");
        if (n > 0 && (size_t)n < cap) { /* half of them name the last closed sale */
            n += chance(50) ? snprintf(out + n, cap - (size_t)n,
                                       ",\"closed\":{\"sale\":\"%s\",\"reason\":\"%s\"}}", sid,
                                       REASON[rnd(4)])
                            : snprintf(out + n, cap - (size_t)n, "}");
        }
        break;
    case 1:
        n = snprintf(out, cap,
                     "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Shop\",\"min\":100,"
                     "\"max\":10000000,\"ttl\":300,\"lang\":\"%s\"},\"sale\":{\"sale\":\"%s\","
                     "\"ref\":\"%s\",\"amount\":%" PRIu64 ",\"upi\":\"%s\",\"ttl\":%u}}",
                     LANG[rnd(3)], sid, ref, (uint64_t)pick_amount(ref), UPI_OK, rnd(400));
        break;
    case 2:
        n = snprintf(out, cap,
                     "{\"t\":\"sale.qr\",\"ref\":\"%s\",\"sale\":\"%s\",\"amount\":%" PRIu64
                     ",\"upi\":\"%s%s\",\"ttl\":%u}",
                     ref, sid, (uint64_t)pick_amount(ref), UPI_OK,
                     chance(5) ? "&tn=a%20longer%20note" : "", rnd(400));
        break;
    case 3:
        n = snprintf(out, cap, "{\"t\":\"sale.rejected\",\"ref\":\"%s\",\"code\":\"%s\"}", ref,
                     REJECT[rnd(5)]);
        break;
    case 4:
        n = snprintf(out, cap, "{\"t\":\"sale.closed\",\"sale\":\"%s\",\"reason\":\"%s\"}", sid,
                     REASON[rnd(4)]);
        break;
    case 5:
        n = snprintf(out, cap,
                     "{\"t\":\"sale.paid\",\"msg\":%" PRIu64 ",\"sale\":\"%s\",\"ref\":\"%s\","
                     "\"amount\":%" PRIu64 ",\"late\":%s,\"age\":%u%s}",
                     msg, sid, ref, (uint64_t)pick_amount(ref), chance(25) ? "true" : "false",
                     chance(80) ? rnd(600) : 550u + rnd(200),
                     chance(50) ? ",\"payer\":\"r***@okbank\"" : "");
        break;
    case 6:
        n = snprintf(out, cap, "{\"t\":\"alert\",\"msg\":%" PRIu64 ",\"code\":\"%s\",\"amount\":%u}",
                     msg, chance(50) ? "mismatch" : "orphan", rnd(100000));
        break;
    case 7:
        n = snprintf(out, cap,
                     "{\"t\":\"ota.offer\",\"version\":\"1.2.%u\",\"url\":\"https://example.invalid/"
                     "fw.bin\",\"sha256\":\"" SHA64 "\",\"size\":%u}",
                     rnd(100), 1u + rnd(4000000));
        break;
    default:
        n = snprintf(out, cap, "{\"t\":\"future.type\",\"x\":[%u,{\"y\":null}]}", rnd(1000));
        break;
    }
    return n < 0 || (size_t)n >= cap ? 0u : (size_t)n;
}

/* -- feeding frames -- */

static uint8_t g_frame[32 + 6000];

/* An authentic frame: the session key, and the count of frames accepted. */
static void feed_authentic(const void *payload, size_t n)
{
    harness_t *h = &Z.h;
    unsigned reconnects = h->reconnects;
    uint32_t conn = h->link.conn;
    size_t len;

    if (!z_live() || !h->srv_has_session) {
        return;
    }
    len = h_srv_seal_with(h->srv_k_s, Z.rx_ok, payload, n, g_frame);
    memcpy(Z.asked, Z.sale.history, sizeof Z.asked);
    Z.feeding_auth = n <= SB_LINK_MAX_PAYLOAD;
    Z.auth_fed++;
    sb_link_on_binary(&h->link, conn, g_frame, len, h->now);
    Z.feeding_auth = false;

    if (n > SB_LINK_MAX_PAYLOAD) {
        /* Rule 1 comes first: too long, whatever the tag. */
        if (h->link.state != SB_LINK_WAITING || h->last_close_code != 4400u) {
            violation("an oversized frame was not closed with 4400");
        }
        return;
    }
    if (h->reconnects != reconnects && h->last_why == SB_LINK_DOWN_BAD_TAG) {
        violation("an authentic frame was refused as a bad tag: the counters drifted");
    }
    if (!h->fail_hmac_key) {
        Z.rx_ok++;
    }
    if (h->link.conn == conn && z_live() && h->link.rx_seq != Z.rx_ok) {
        violation("the receive counter is not the number of authentic frames");
    }
}

/* A frame that is not authentic, in one of many ways. */
static void feed_forged(void)
{
    harness_t *h = &Z.h;
    char payload[700];
    size_t n = gen_message(payload, sizeof payload, -1);
    size_t len = 0;
    uint8_t key[32];
    unsigned delivered_before = h->delivers;
    unsigned stores_before = h->stores;
    unsigned binaries_before = h->binaries;
    bool was_live = z_live();
    bool in_handshake = h->link.state == SB_LINK_CHALLENGE || h->link.state == SB_LINK_WELCOME;
    sb_link_state_t before = h->link.state;
    uint32_t how = rnd(10);
    size_t i;

    memcpy(key, h->srv_k_s, 32);
    switch (how) {
    case 0: /* one bit flipped somewhere in a good frame */
        len = h_srv_seal_with(key, Z.rx_ok, payload, n, g_frame);
        g_frame[rnd((uint32_t)len)] ^= (uint8_t)(1u << rnd(8));
        break;
    case 1: /* a frame was dropped before this one */
        len = h_srv_seal_with(key, Z.rx_ok + 1u + rnd(3), payload, n, g_frame);
        break;
    case 2: /* an earlier frame again */
        len = h_srv_seal_with(key, Z.rx_ok > 0u ? Z.rx_ok - 1u - rnd((uint32_t)(Z.rx_ok > 4u ? 4u : Z.rx_ok))
                                               : UINT64_MAX,
                              payload, n, g_frame);
        break;
    case 3: /* another key (another connection, or a guess) */
        key[rnd(32)] ^= (uint8_t)(1u + rnd(255));
        len = h_srv_seal_with(key, Z.rx_ok, payload, n, g_frame);
        break;
    case 4: /* the device's own last frame, sent back */
        len = h->last_frame_len;
        memcpy(g_frame, h->last_frame, len);
        if (len < 34u) {
            len = h_srv_seal_with(key, Z.rx_ok + 7u, payload, n, g_frame);
        }
        break;
    case 5: /* the right tag with the payload cut short or lengthened */
        len = h_srv_seal_with(key, Z.rx_ok, payload, n, g_frame);
        if (chance(50) && len > 35u) {
            len -= 1u + rnd((uint32_t)(len - 34u));
        } else {
            g_frame[len++] = (uint8_t)(chance(50) ? ' ' : rnd(256));
        }
        break;
    case 6: /* payload changed after sealing */
        len = h_srv_seal_with(key, Z.rx_ok, payload, n, g_frame);
        {
            uint8_t copy[700];
            size_t m;
            memcpy(copy, payload, n);
            m = mutate(copy, n, sizeof copy);
            if (m == n && memcmp(copy, payload, n) == 0) {
                copy[0] ^= 1u;
            }
            memcpy(g_frame + 32, copy, m);
            len = 32u + m;
        }
        break;
    case 7: /* noise of a legal size */
        len = 34u + rnd(600);
        for (i = 0; i < len; i++) {
            g_frame[i] = (uint8_t)rnd(256);
        }
        break;
    case 8: /* a wrong size (rule 1) */
        len = chance(60) ? rnd(34) : (chance(40) ? 4129u : 4129u + rnd(1000));
        for (i = 0; i < len; i++) {
            g_frame[i] = (uint8_t)rnd(256);
        }
        break;
    default: /* an all-zero tag */
        len = 32u + n;
        memset(g_frame, 0, 32);
        memcpy(g_frame + 32, payload, n);
        break;
    }

    Z.bad_fed++;
    sb_link_on_binary(&h->link, h->link.conn, g_frame, len, h->now);

    if (h->delivers != delivered_before || h->stores != stores_before) {
        violation("a forged frame was delivered or stored");
    }
    if (h->binaries != binaries_before) {
        violation("the device answered a forged frame");
    }
    if (was_live && !h->fail_hmac_key) {
        uint16_t want = (len < 34u || len > 4128u) ? 4400u : 4403u;
        if (h->link.state != SB_LINK_WAITING || h->last_close_code != want) {
            violation("a forged frame did not close the connection with the right code");
        }
        if (want == 4403u) {
            Z.code_4403++;
        }
    } else if (in_handshake) {
        if (h->link.state != SB_LINK_WAITING || h->last_close_code != 4400u) {
            violation("a binary frame during the handshake was not closed with 4400");
        }
    } else if (!was_live && h->link.state != before) {
        violation("a binary frame changed the state of a link with no connection");
    }
}

/* -- one step, by state -- */

static const uint16_t CLOSE_CODES[] = { 1000, 1001, 1006, 1012, 4400, 4401, 4403, 4408, 4409,
                                        4429, 1005, 0, 65535 };

static void feed_text(void)
{
    harness_t *h = &Z.h;
    uint8_t text[1200];
    size_t len;
    bool was_live = z_live();
    unsigned delivered_before = h->delivers;

    if (chance(30)) {
        size_t i;

        len = rnd(700);
        for (i = 0; i < len; i++) {
            text[i] = (uint8_t)rnd(256);
        }
    } else {
        const char *src = CORPUS[rnd((uint32_t)CORPUS_N)];
        len = strlen(src);
        memcpy(text, src, len);
        if (chance(70)) {
            len = mutate(text, len, sizeof text);
        }
    }
    Z.text_fed++;
    sb_link_on_text(&h->link, h->link.conn, text, len, h->now);
    if (h->delivers != delivered_before) {
        violation("a text frame was delivered");
    }
    if (was_live && (h->link.state != SB_LINK_WAITING || h->last_close_code != 4400u)) {
        violation("a text frame after the handshake was not closed with 4400");
    }
}

/* An event that carries the number of another connection: must do nothing. */
static void feed_stale(void)
{
    harness_t *h = &Z.h;
    uint32_t conn = h->link.conn + (chance(50) ? 1u : (uint32_t)-1) * (1u + rnd(3));
    sb_link_state_t before = h->link.state;
    unsigned long actions = h->total_actions;
    uint64_t rx = h->link.rx_seq, tx = h->link.tx_seq;
    char payload[700];
    size_t n = gen_message(payload, sizeof payload, -1);
    size_t len;

    switch (rnd(5)) {
    case 0: sb_link_on_open(&h->link, conn, true, h->now); break;
    case 1: sb_link_on_closed(&h->link, conn, CLOSE_CODES[rnd(13)], h->now); break;
    case 2: sb_link_on_pong(&h->link, conn, h->now); break;
    case 3:
        sb_link_on_text(&h->link, conn, (const uint8_t *)payload, n, h->now);
        break;
    default:
        /* Even a perfectly sealed frame, if it comes from another connection. */
        len = h_srv_seal_with(h->srv_k_s, Z.rx_ok, payload, n, g_frame);
        sb_link_on_binary(&h->link, conn, g_frame, len, h->now);
        break;
    }
    Z.stale_fed++;
    if (h->link.state != before || h->total_actions != actions || h->link.rx_seq != rx ||
        h->link.tx_seq != tx) {
        violation("an event of another connection had an effect");
    }
}

/* The power goes, and comes back. Only the flash is left. */
static void check_invariants(void);

static void power_cut(void)
{
    harness_t *h = &Z.h;
    const sb_sale_io_t sale_io = Z.sale.io;
    const sb_announce_io_t ann_io = Z.ann.io;
    const sb_link_io_t link_io = h_io(h);
    sb_link_config_t cfg;

    check_invariants(); /* what this step did before the cut */
    Z.cuts++;
    Z.cut_sounds += Z.playing ? 1u : 0u;
    memset(&cfg, 0, sizeof cfg);
    cfg.device_id = PV_DEVICE_ID;
    cfg.fw_version = "0.1.0-test";
    cfg.has_last_msg = h->has_stored;
    cfg.last_msg = h->stored_msg;
    h->srv_has_session = false;
    h->log_len = 0;
    if (!sb_link_init(&h->link, &link_io, &cfg) || !sb_sale_init(&Z.sale, &sale_io, 0)) {
        violation("no start after a power cut");
    }
    Z.playing = false;
    Z.known = false;
    (void)sb_announce_init(&Z.ann, &ann_io, Z.flash, h->has_stored ? h->stored_msg : 0u,
                           SB_LINK_RESET_POWERON);
    /* What was not stored is lost here, so the server must still have it: no
     * ack may have gone out for it. The acks are checked after every step. */
    Z.open_n = 0;
    Z.prev_sale_state = SB_SALE_IDLE;
}

static void random_event(void)
{
    harness_t *h = &Z.h;

    switch (rnd(12)) {
    case 0:
    case 1:
        g_step = "advance";
        z_advance(rnd(3000));
        break;
    case 2:
        g_step = "long advance";
        z_advance(rnd(45000));
        break;
    case 3:
        g_step = "pong";
        sb_link_on_pong(&h->link, h->link.conn, h->now);
        break;
    case 4:
        g_step = "closed";
        sb_link_on_closed(&h->link, h->link.conn, CLOSE_CODES[rnd(13)], h->now);
        break;
    case 5:
        g_step = "text";
        feed_text();
        break;
    case 6:
    case 7:
        g_step = "forged frame";
        feed_forged();
        break;
    case 8:
        g_step = "stale event";
        feed_stale();
        break;
    case 9:
        g_step = "open again";
        sb_link_on_open(&h->link, h->link.conn, chance(80), h->now);
        break;
    case 10:
        g_step = "application send";
        switch (rnd(4)) {
        case 0: {
            char ref[17];
            rand_ref(ref);
            (void)sb_link_send_sale_create(&h->link, chance(90) ? ref : "XYZ", 100u + rnd(20000000));
            break;
        }
        case 1:
            (void)sb_link_send_sale_cancel(&h->link, chance(90) ? "s_1" : "");
            break;
        case 2: {
            sb_link_status_t st;
            memset(&st, 0, sizeof st);
            st.voice = chance(90) ? "v1" : NULL;
            st.power = (sb_link_power_t)rnd(4);
            st.reset = (sb_link_reset_t)rnd(7);
            st.rssi_dbm = -(int32_t)rnd(100);
            (void)sb_link_send_status(&h->link, chance(95) ? &st : NULL);
            break;
        }
        default:
            (void)sb_link_send_ota_result(&h->link, "1.2.3", chance(50), chance(50) ? "ok" : NULL);
            break;
        }
        break;
    default:
        g_step = "stop and start";
        if (chance(10)) {
            sb_link_stop(&h->link);
            h->srv_has_session = false;
            sb_sale_on_link_down(&Z.sale, h->now); /* the platform tells the sale */
        } else if (chance(8)) {
            g_step = "power cut";
            power_cut();
        }
        break;
    }
}

static void press_keys(void)
{
    static const sb_key_t K[] = { SB_KEY_0, SB_KEY_1, SB_KEY_2, SB_KEY_5, SB_KEY_9, SB_KEY_DOT,
                                  SB_KEY_CLEAR, SB_KEY_ENTER, SB_KEY_ENTER, SB_KEY_ENTER,
                                  SB_KEY_CANCEL, SB_KEY_REPEAT, SB_KEY_MENU };
    uint32_t n = 1u + rnd(5);

    g_step = "keys";
    while (n-- > 0u) {
        sb_sale_on_key(&Z.sale, K[rnd((uint32_t)(sizeof K / sizeof K[0]))], Z.h.now);
    }
}

static void do_good_handshake(void)
{
    harness_t *h = &Z.h;

    g_step = "handshake";
    if (h->link.state == SB_LINK_CONNECTING) {
        h_open(h);
    }
    if (h->link.state == SB_LINK_CHALLENGE) {
        h_challenge(h);
        Z.challenged_conn = h->link.conn;
    }
    if (h->link.state != SB_LINK_WELCOME) {
        return; /* a fault was injected */
    }
    if (Z.challenged_conn != h->link.conn) {
        /* The device answered a challenge that came from somewhere else
         * (a text frame of this run): the real server has no part in it. */
        return;
    }
    if (!h_srv_take_hello(h)) {
        violation("the server could not accept the device's hello");
        return;
    }
    h_welcome(h);
    if (h->fail_hmac_dev) {
        return;
    }
    if (h->link.state != SB_LINK_SYNCING) {
        violation("a correct welcome did not complete the handshake");
        return;
    }
    Z.rx_ok = 0;
    Z.handshakes++;
}

static void step(void)
{
    harness_t *h = &Z.h;
    char payload[700];
    size_t n;

    /* Now and then one platform call fails for the length of one step. */
    if (chance(2)) {
        switch (rnd(6)) {
        case 0: h->fail_hmac_dev = true; break;
        case 1: h->fail_hmac_key = true; break;
        case 2: h->fail_random = true; break;
        case 3: h->fail_store = true; break;
        case 4: h->fail_send_text = true; break;
        default: h->fail_send_binary = true; break;
        }
    }

    switch (h->link.state) {
    case SB_LINK_STOPPED:
        if (chance(90)) {
            g_step = "start";
            sb_link_start(&h->link, h->now);
        } else {
            random_event();
        }
        break;
    case SB_LINK_WAITING:
        if (chance(80)) {
            g_step = "wait";
            z_advance(200u + rnd(4000));
        } else {
            random_event();
        }
        break;
    case SB_LINK_CONNECTING:
        if (chance(45)) {
            do_good_handshake();
        } else if (chance(20)) {
            g_step = "open without the subprotocol";
            sb_link_on_open(&h->link, h->link.conn, false, h->now);
            if (h->link.state != SB_LINK_WAITING || h->last_close_code != 1002u) {
                violation("a missing subprotocol was not closed with 1002");
            }
            Z.code_1002++;
        } else if (chance(70)) {
            g_step = "open only";
            h_open(h);
        } else {
            random_event();
        }
        break;
    case SB_LINK_CHALLENGE:
        if (chance(35)) {
            do_good_handshake();
        } else if (chance(70)) {
            g_step = "challenge only";
            h_challenge(h);
            Z.challenged_conn = h->link.conn;
        } else {
            random_event();
        }
        break;
    case SB_LINK_WELCOME:
        if (chance(40)) {
            do_good_handshake();
        } else if (chance(65)) {
            /* A server that does not know K_dev: any proof but the right one. */
            char text[96];
            char hex[65];
            uint8_t proof[32];
            size_t i;

            g_step = "wrong server proof";
            (void)h_srv_take_hello(h);
            h->srv_has_session = false;
            memcpy(proof, h->srv_proof_s, 32);
            if (chance(50)) {
                proof[rnd(32)] ^= (uint8_t)(1u << rnd(8));
            } else {
                for (i = 0; i < 32u; i++) {
                    proof[i] = (uint8_t)rnd(256);
                }
                proof[0] = (uint8_t)~h->srv_proof_s[0];
            }
            test_hex(proof, 32, hex);
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            h_srv_text(h, text);
            if (h->link.state != SB_LINK_WAITING ||
                (!h->fail_hmac_dev && h->last_close_code != 4401u)) {
                violation("a wrong server proof did not end the connection with 4401");
            }
            Z.code_4401++;
        } else {
            random_event();
        }
        break;
    case SB_LINK_SYNCING:
    case SB_LINK_READY:
    default:
        if (!h->srv_has_session) {
            violation("the link has a session that the real server never made");
            break;
        }
        if (h->link.state == SB_LINK_SYNCING && chance(50)) {
            g_step = "ready";
            n = gen_message(payload, sizeof payload, (int)rnd(2));
            feed_authentic(payload, n);
        } else if (chance(50)) {
            g_step = "authentic message";
            n = gen_message(payload, sizeof payload, -1);
            feed_authentic(payload, n);
        } else if (chance(35)) {
            g_step = "forged frame";
            feed_forged();
        } else if (chance(25)) {
            /* The real server, sending something this firmware does not
             * expect: right tag, strange content. Whatever comes of it is
             * authentic. */
            static uint8_t big[5200];
            g_step = "authentic but strange";
            n = gen_message(payload, sizeof payload, -1);
            memcpy(big, payload, n);
            if (chance(5)) {
                memset(big + n, ' ', sizeof big - n);
                n = chance(50) ? 4094u + rnd(5) : 4000u + rnd(1200); /* around the limit */
            } else {
                n = mutate(big, n, 700);
            }
            feed_authentic(big, n);
        } else if (chance(35)) {
            press_keys();
        } else {
            random_event();
        }
        break;
    }

    h->fail_hmac_dev = h->fail_hmac_key = h->fail_random = false;
    h->fail_store = h->fail_send_text = h->fail_send_binary = false;
    if (Z.playing && chance(3)) {
        g_step = "power cut during a sound";
        power_cut();
    } else if (chance(30)) {
        z_sounds();
    }
}

/* -- what must hold after every step -- */

static void check_invariants(void)
{
    static const uint8_t ZERO[32] = { 0 };
    harness_t *h = &Z.h;
    sb_link_state_t ls = h->link.state;
    sb_sale_state_t ss = sb_sale_state(&Z.sale);

    if ((unsigned)ls > (unsigned)SB_LINK_READY) {
        violation("the link is in no defined state");
        return;
    }
    if ((unsigned)ss > (unsigned)SB_SALE_ERROR) {
        violation("the sale machine is in no defined state");
        return;
    }
    Z.link_states[ls]++;
    Z.sale_states[ss]++;
    if (ls < SB_LINK_SYNCING &&
        (memcmp(h->link.k_s, ZERO, 32) != 0 || h->link.rx_seq != 0u || h->link.tx_seq != 0u)) {
        violation("the session key or a counter outlived the session");
    }
    if (ls >= SB_LINK_SYNCING && memcmp(h->link.k_s, h->srv_k_s, 32) != 0) {
        violation("the device and the server hold different session keys");
    }
    if (h->dev_frames_bad != 0u) {
        violation("the server could not accept a frame the device sent");
    }
    if (ls >= SB_LINK_SYNCING && h->link.tx_seq != h->srv_rx_seq) {
        violation("the send counter is not the number of frames the server accepted");
    }
    if (sb_link_is_ready(&h->link) != (ls == SB_LINK_READY)) {
        violation("sb_link_is_ready disagrees with the state");
    }
    if (Z.sale.online != (ls == SB_LINK_READY)) {
        violation("the sale machine's idea of the link is wrong");
    }
    /* R2 and R4 as transitions: PAID only in a step that announced a
     * payment, CLOSED only in a step that delivered the server's word. */
    if (ss == SB_SALE_PAID && Z.prev_sale_state != SB_SALE_PAID &&
        Z.paid_said == Z.paid_said_before) {
        violation("PAID came up in a step that announced no payment");
    }
    if (ss == SB_SALE_CLOSED && Z.prev_sale_state != SB_SALE_CLOSED && !Z.server_closed_word) {
        violation("CLOSED came up without sale.closed or ready from the server");
    }
    if ((ss == SB_SALE_PAID || ss == SB_SALE_CLOSED) && ss != Z.prev_sale_state &&
        ls < SB_LINK_SYNCING && !Z.server_closed_word && Z.paid_said == Z.paid_said_before) {
        violation("a sale ended on the screen while the link was down");
    }
    Z.prev_sale_state = ss;
    Z.paid_said_before = Z.paid_said;
    Z.server_closed_word = false;
    if (h->has_stored && h->stored_msg != Z.stored_seen) {
        size_t i;
        size_t left = 0;
        bool found = false;

        if (h->stored_msg < Z.stored_seen) {
            violation("the stored message number went down");
        }
        for (i = 0; i < Z.open_n; i++) {
            found = found || Z.open[i].msg == h->stored_msg;
            if (Z.open[i].msg > h->stored_msg) {
                Z.open[left++] = Z.open[i];
            } else if (!Z.open[i].dealt_with) {
                violation("a message was stored as handled that nobody heard or confirmed");
            }
        }
        Z.open_n = left;
        if (!found) {
            violation("a message number was stored that was never delivered");
        }
        Z.stored_seen = h->stored_msg;
    }
    if (h->acks_len > 0u) {
        /* Every ack is for a number that was delivered and stored. */
        size_t i;
        for (i = 0; i < h->acks_len; i++) {
            if (!Z.has_max || h->acks[i] > Z.max_msg || !h->has_stored ||
                h->acks[i] > h->stored_msg) {
                violation("an ack was sent for a message not delivered and stored");
            }
        }
        Z.dup_acked += h->acks_len;
        h->acks_len = 0;
    }
    switch (h->last_close_code) {
    case 4400: Z.code_4400++; break;
    case 4408: Z.code_4408++; break;
    case 1000:
        Z.code_1000++;
        Z.behind += h->last_why == SB_LINK_DOWN_BEHIND ? 1u : 0u;
        break;
    default: break;
    }
    h->last_close_code = 0;
    if (h->log_len > H_LOG_MAX / 2u) {
        h_clear_log(h);
    }
}

/* A server that behaves: the link must come back to READY in bounded time. */
static void recover(void)
{
    harness_t *h = &Z.h;
    sb_ms_t give_up = h->now + 400000u;
    char payload[700];
    size_t n;

    g_step = "recover";
    while (h->link.state != SB_LINK_READY && h->now < give_up && g_violations == 0ul) {
        switch (h->link.state) {
        case SB_LINK_STOPPED:
            sb_link_start(&h->link, h->now);
            break;
        case SB_LINK_WAITING:
            z_advance(250);
            break;
        case SB_LINK_CONNECTING:
            do_good_handshake();
            break;
        case SB_LINK_CHALLENGE:
        case SB_LINK_WELCOME:
            sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
            break;
        case SB_LINK_SYNCING:
        default:
            n = gen_message(payload, sizeof payload, 0);
            feed_authentic(payload, n);
            break;
        }
    }
    if (h->link.state != SB_LINK_READY) {
        violation("a well-behaved server could not bring the link back to READY");
    }
    Z.recoveries++;
    check_invariants();
}

SB_TEST(link_and_sale_under_random_frames)
{
    harness_t *h = &Z.h;
    unsigned long iters = 5ul * env_ul("SB_FUZZ_ITERS", 300000ul);
    sb_sale_io_t io;
    sb_announce_io_t ann_io;
    char payload[700];
    char ref[17];
    size_t n;
    unsigned long i;
    int k;

    g_rng = env_ul("SB_FUZZ_SEED", 20261225ul) * 6364136223846793005ull + 1442695040888963407ull;
    g_violations = 0;
    memset(&Z, 0, sizeof Z);
    SB_REQUIRE(h_init(h));
    h->on_deliver = z_on_deliver;
    h->on_down = z_on_down;
    h->jitter_raw = 0;
    h->hold = true; /* the end of the sound decides, not the delivery */
    memset(&ann_io, 0, sizeof ann_io);
    ann_io.play = za_play;
    ann_io.note = za_note;
    ann_io.handled = za_heard;
    ann_io.unheard = za_unheard;
    (void)sb_announce_init(&Z.ann, &ann_io, 0, 0, SB_LINK_RESET_POWERON);
    memset(&io, 0, sizeof io);
    io.random = zs_random;
    io.send_create = zs_create;
    io.send_cancel = zs_cancel;
    io.show = zs_show;
    io.announce = zs_announce;
    io.handled = zs_handled;
    SB_REQUIRE(sb_sale_init(&Z.sale, &io, 0));

    for (i = 0; i < iters && g_violations == 0ul; i++) {
        g_iter = i;
        h->jitter_raw = rnd(100000);
        step();
        check_invariants();
        if (i % 5000ul == 4999ul) {
            recover();
        }
    }

    /* After all of that, an ordinary sale still works from end to end. */
    if (g_violations == 0ul) {
        recover();
        g_step = "final sale";
        /* Let every sound end, and confirm what the speaker left to the screen:
         * after that nothing may be open. */
        for (k = 0; k < 4000 && (Z.open_n > 0u || sb_sale_view(&Z.sale)->notice_waits ||
                                 sb_announce_busy(&Z.ann)); k++) {
            h->auto_pong = true;
            sb_sale_on_key(&Z.sale, SB_KEY_ENTER, h->now);
            z_advance(SB_SALE_SEEN_MS + 1u);
            check_invariants();
        }
        SB_CHECK_EQ_U(Z.open_n, 0);
        recover();
        for (k = 0; k < 6 && sb_sale_state(&Z.sale) != SB_SALE_IDLE; k++) {
            if (Z.sale.state == SB_SALE_SHOWING || Z.sale.state == SB_SALE_CHECKING) {
                n = (size_t)snprintf(payload, sizeof payload,
                                     "{\"t\":\"sale.closed\",\"sale\":\"%.40s\",\"reason\":\"failed\"}",
                                     Z.sale.sale_id);
                feed_authentic(payload, n);
            } else if (Z.sale.state == SB_SALE_REQUESTING) {
                h->auto_pong = true;
                z_advance(SB_SALE_REQUEST_TIMEOUT_MS);
            } else {
                sb_sale_on_key(&Z.sale, SB_KEY_CANCEL, h->now);
            }
        }
        SB_CHECK_EQ_I(sb_sale_state(&Z.sale), SB_SALE_IDLE);
        recover();
        sb_sale_on_key(&Z.sale, SB_KEY_CANCEL, h->now); /* empty the line */
        sb_sale_on_key(&Z.sale, SB_KEY_4, h->now);
        sb_sale_on_key(&Z.sale, SB_KEY_2, h->now);
        sb_sale_on_key(&Z.sale, SB_KEY_ENTER, h->now);
        SB_CHECK_EQ_I(sb_sale_state(&Z.sale), SB_SALE_REQUESTING);
        SB_CHECK(strstr(h->last_payload, "\"t\":\"sale.create\"") != NULL);
        SB_CHECK(strstr(h->last_payload, "\"amount\":4200") != NULL);
        memcpy(ref, Z.sale.ref, sizeof ref);
        n = (size_t)snprintf(payload, sizeof payload,
                             "{\"t\":\"sale.qr\",\"ref\":\"%s\",\"sale\":\"s_final\",\"amount\":4200,"
                             "\"upi\":\"%s\",\"ttl\":300}",
                             ref, UPI_OK);
        feed_authentic(payload, n);
        SB_CHECK_EQ_I(sb_sale_state(&Z.sale), SB_SALE_SHOWING);
        {
            unsigned long said = Z.paid_said;
            uint64_t msg = (Z.has_max ? Z.max_msg : 0u) + 1u;

            n = (size_t)snprintf(payload, sizeof payload,
                                 "{\"t\":\"sale.paid\",\"msg\":%" PRIu64 ",\"sale\":\"s_final\","
                                 "\"ref\":\"%s\",\"amount\":4200,\"late\":false,\"age\":0}",
                                 msg, ref);
            feed_authentic(payload, n);
            SB_CHECK_EQ_I(sb_sale_state(&Z.sale), SB_SALE_PAID);
            SB_CHECK_EQ_U(Z.paid_said, said + 1ul);
            SB_CHECK_EQ_U(Z.sale.last.amount, 4200);
            /* No ack before it was heard, however long that takes. */
            SB_CHECK_EQ_U(h_count_acks(h, msg), 0);
            for (k = 0; k < 2000 && !(h->has_stored && h->stored_msg == msg); k++) {
                sb_sale_on_key(&Z.sale, SB_KEY_ENTER, h->now); /* confirms what is unheard */
                h->now += 250u;
                sb_sale_tick(&Z.sale, h->now);
                z_sounds();
            }
            SB_CHECK(h->has_stored && h->stored_msg == msg);
            SB_CHECK_EQ_U(h_count_acks(h, msg), 1);
        }
        check_invariants();
        sb_link_stop(&h->link);
        sb_sale_on_link_down(&Z.sale, h->now);
        h->srv_has_session = false;
        check_invariants();
        SB_CHECK_EQ_I(h->link.state, SB_LINK_STOPPED);
    }

    printf("  link: %lu steps, %lu handshakes, %lu authentic frames, %lu forged frames, "
           "%lu text frames, %lu stale events, %lu recoveries\n",
           i, Z.handshakes, Z.auth_fed, Z.bad_fed, Z.text_fed, Z.stale_fed, Z.recoveries);
    printf("  link: %lu messages delivered, %lu acks sent, %u device frames accepted by the server, "
           "%u refused\n",
           Z.delivered, Z.dup_acked, h->dev_frames_ok, h->dev_frames_bad);
    printf("  sound: %lu power cuts, %lu of them during a sound, %lu messages left to the screen, "
           "at most %lu open, %lu times too many\n",
           Z.cuts, Z.cut_sounds, Z.unheard, Z.most_open, Z.behind);
    printf("  closes sent: 4403 x %lu, 4400 x %lu, 4401 x %lu, 4408 x %lu, 1002 x %lu, 1000 x %lu\n",
           Z.code_4403, Z.code_4400, Z.code_4401, Z.code_4408, Z.code_1002, Z.code_1000);
    printf("  sale: %lu payments announced, %lu alerts, %lu repeats, %lu screens; steps in "
           "IDLE %lu, REQUESTING %lu, SHOWING %lu, CHECKING %lu, PAID %lu, CLOSED %lu, ERROR %lu\n",
           Z.paid_said, Z.alerts_said, Z.repeats, Z.shows, Z.sale_states[0], Z.sale_states[1],
           Z.sale_states[2], Z.sale_states[3], Z.sale_states[4], Z.sale_states[5],
           Z.sale_states[6]);
    SB_CHECK_EQ_U(g_violations, 0);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);

    /* The run was not trivially quiet: every state and every path was used. */
    for (k = 0; k <= (int)SB_LINK_READY; k++) {
        SB_CHECK(Z.link_states[k] > iters / 1000ul);
    }
    for (k = 0; k <= (int)SB_SALE_ERROR; k++) {
        SB_CHECK(Z.sale_states[k] > iters / 2000ul);
    }
    SB_CHECK(Z.handshakes > iters / 100ul);
    SB_CHECK(Z.auth_fed > iters / 20ul);
    SB_CHECK(Z.bad_fed > iters / 20ul);
    SB_CHECK(Z.delivered > iters / 50ul);
    SB_CHECK(Z.paid_said > iters / 2000ul);
    SB_CHECK(Z.alerts_said > iters / 5000ul);
    SB_CHECK(Z.cuts > iters / 5000ul);
    SB_CHECK(Z.cut_sounds > iters / 20000ul);
    SB_CHECK(Z.unheard > iters / 20000ul);
    SB_CHECK(Z.code_4403 > iters / 100ul);
    SB_CHECK(Z.code_4400 > iters / 1000ul);
    SB_CHECK(Z.code_4401 > iters / 1000ul);
    SB_CHECK(Z.code_1002 > iters / 1000ul);
    SB_CHECK(Z.code_4408 > 0ul);
    SB_CHECK(h->dev_frames_ok > iters / 100ul);
}

int main(void)
{
    sb_test_begin("fuzz (JSON reader, link, sale)");
    SB_RUN(json_reader_and_message_parser);
    SB_RUN(link_and_sale_under_random_frames);
    return sb_test_end();
}
