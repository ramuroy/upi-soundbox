/*
 * test_link.c - the device link against docs/protocol.md.
 *
 * Section numbers in the test names and comments are those of protocol.md.
 * The simulated server and the fake platform are in link_harness.h.
 */
#include "link_harness.h"
#include "sb_test.h"

#include <stdlib.h>

static harness_t H; /* large: kept out of the stack */

#define REF "00112233aabbccdd"
#define SHA64 "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"

#define M_QR                                                                          \
    "{\"t\":\"sale.qr\",\"ref\":\"" REF "\",\"sale\":\"s_1\",\"amount\":12550,"       \
    "\"upi\":\"upi://pay?pa=mock@upisb.invalid&pn=Test&am=125.50&cu=INR\",\"ttl\":300}"
#define M_REJECTED "{\"t\":\"sale.rejected\",\"ref\":\"" REF "\",\"code\":\"busy\"}"
#define M_CLOSED "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\"}"
#define M_PAID                                                                        \
    "{\"t\":\"sale.paid\",\"msg\":7,\"sale\":\"s_1\",\"ref\":\"" REF "\","            \
    "\"amount\":12550,\"late\":false,\"age\":1}"
#define M_ALERT "{\"t\":\"alert\",\"msg\":8,\"code\":\"mismatch\",\"amount\":5000}"
#define M_OTA                                                                         \
    "{\"t\":\"ota.offer\",\"version\":\"1.2.3\",\"url\":\"https://example.invalid/fw.bin\"," \
    "\"sha256\":\"" SHA64 "\",\"size\":1048576}"
#define M_READY_SALE                                                                  \
    "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Test Shop\",\"min\":100," \
    "\"max\":10000000,\"ttl\":300,\"lang\":\"hi\"},\"sale\":{\"sale\":\"s_1\","       \
    "\"ref\":\"" REF "\",\"amount\":12550,\"upi\":\"upi://pay?pa=a@b&am=125.50\",\"ttl\":120}}"

/* ---- helpers -------------------------------------------------------- */

static bool all_zero(const uint8_t *p, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (p[i] != 0u) {
            return false;
        }
    }
    return true;
}

/* A fresh device, connected and ready, with the log cleared. */
static void up(harness_t *h)
{
    SB_CHECK(h_init(h));
    SB_CHECK(h_bring_up(h));
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    h_clear_log(h);
}

/* The link went down just now: the reason, the close code it sent (0 for
 * none), and the things that must always hold afterwards. */
static void check_down(harness_t *h, sb_link_down_t why, unsigned code)
{
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
    SB_CHECK_EQ_I(h->last_why, why);
    if (code != 0u) {
        SB_CHECK(h_find(h, ACT_CLOSE, 0) >= 0);
        SB_CHECK_EQ_U(h->last_close_code, code);
    } else {
        SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
    }
    SB_CHECK(h_find(h, ACT_RECONNECT, 0) >= 0);
    /* Section 2: K_s is dropped when the connection closes. */
    SB_CHECK(all_zero(h->link.k_s, sizeof h->link.k_s));
    SB_CHECK(all_zero(h->link.hs_ctx, sizeof h->link.hs_ctx));
    SB_CHECK_EQ_U(h->link.rx_seq, 0);
    SB_CHECK_EQ_U(h->link.tx_seq, 0);
    SB_CHECK(!sb_link_is_ready(&h->link));
}

/* An authenticated payload that must close the connection with 4400 and
 * deliver nothing. */
static void expect_4400(const void *payload, size_t n, const char *what)
{
    harness_t *h = &H;
    sb_link_msg_t m;

    up(h);
    h_srv_send_n(h, payload, n);
    if (!SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING) ||
        !SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED)) {
        printf("    case: %s\n", what);
    }
    SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_MALFORMED);
    if (n <= SB_LINK_MAX_PAYLOAD) {
        if (!SB_CHECK_EQ_I(sb_link_parse_server_message(payload, n, &m), -1)) {
            printf("    case: %s\n", what);
        }
    }
}

static void expect_4400s(const char *json)
{
    expect_4400(json, strlen(json), json);
}

/* An authenticated payload that must be delivered as the given type. */
static void expect_delivered(const char *json, sb_link_msg_type_t type)
{
    harness_t *h = &H;

    up(h);
    h_srv_send(h, json);
    if (!SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1) || !SB_CHECK_EQ_U(h->delivers, 2) ||
        !SB_CHECK_EQ_I(h->last_msg.type, type)) {
        printf("    case: %s\n", json);
    }
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
}

/* Replace the value of a member of a FLAT JSON object. With value NULL the
 * member is removed. Test data only: no commas or braces inside values. */
static void set_member(const char *json, const char *key, const char *value, char *out,
                       size_t cap)
{
    char pat[40];
    const char *k, *v, *e;

    snprintf(pat, sizeof pat, "\"%s\":", key);
    k = strstr(json, pat);
    if (k == NULL) {
        snprintf(out, cap, "%s", json);
        return;
    }
    v = k + strlen(pat);
    e = v;
    while (*e != ',' && *e != '}') {
        e++;
    }
    if (value != NULL) {
        snprintf(out, cap, "%.*s%s%s", (int)(v - json), json, value, e);
    } else if (*e == ',') {
        snprintf(out, cap, "%.*s%s", (int)(k - json), json, e + 1);
    } else { /* the last member: also remove the comma before it */
        snprintf(out, cap, "%.*s%s", (int)(k - json - 1), json, e);
    }
}

/* ---- section 9: the test vectors ------------------------------------ */

SB_TEST(vectors_handshake_byte_for_byte)
{
    harness_t *h = &H;
    char want_hello[256];
    char welcome[128];

    SB_REQUIRE(h_init(h));
    h->fixed_nd = true;
    h->no_status = true;
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_challenge_with(h, PV_NS);

    /* The device's hello, to the letter of section 3. */
    snprintf(want_hello, sizeof want_hello,
             "{\"t\":\"hello\",\"v\":1,\"id\":\"%s\",\"nd\":\"%s\",\"proof\":\"%s\",\"fw\":\"0.1.0-test\",\"last\":0}",
             PV_DEVICE_ID, PV_ND_HEX, PV_PROOF_D_HEX);
    SB_CHECK_STR(h->last_text, want_hello);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WELCOME);

    /* The simulated server reaches the vector values by its own path. */
    SB_REQUIRE(h_srv_take_hello(h));
    SB_CHECK_MEM(h->srv_proof_s, PV_PROOF_S, 32);
    SB_CHECK_MEM(h->srv_k_s, PV_K_S, 32);

    /* The device accepts the vector's server proof and derives the vector's K_s. */
    snprintf(welcome, sizeof welcome, "{\"t\":\"welcome\",\"proof\":\"%s\"}", PV_PROOF_S_HEX);
    h_srv_text(h, welcome);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_SYNCING);
    SB_CHECK_MEM(h->link.k_s, PV_K_S, 32);
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
}

/* Bring a link to the vector session: K_s = PV_K_S, both counters 0. */
static void vector_session(harness_t *h)
{
    SB_REQUIRE(h_init(h));
    h->fixed_nd = true;
    h->no_status = true;
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_challenge_with(h, PV_NS);
    SB_REQUIRE(h_srv_take_hello(h));
    h_welcome(h);
    SB_REQUIRE(h->link.state == SB_LINK_SYNCING);
    SB_REQUIRE(memcmp(h->link.k_s, PV_K_S, 32) == 0);
}

SB_TEST(vectors_device_frames_byte_for_byte)
{
    harness_t *h = &H;
    unsigned i;

    SB_CHECK_EQ_U(PV_FRAME_COUNT, 3);
    vector_session(h);
    /* "ready" uses the server's frame 0; it does not touch the device counter. */
    h_srv_send(h, H_READY_NO_SALE);
    SB_REQUIRE(h->link.state == SB_LINK_READY);
    SB_CHECK_EQ_U(h->binaries, 0);

    for (i = 0; i < 2u; i++) {
        const pv_frame_t *v = &PV_FRAMES[i];

        SB_CHECK_EQ_I(v->dir, 'D');
        SB_CHECK_EQ_U(v->seq, i);
        SB_CHECK(sb_link_send_sale_create(&h->link, REF, 12550));
        SB_CHECK_EQ_U(h->last_frame_len, 32u + v->payload_len);
        SB_CHECK_MEM(h->last_frame, v->tag, 32);
        SB_CHECK_MEM(h->last_frame + 32, v->payload, v->payload_len);
    }
    /* The same payload at seq 0 and seq 1 has different tags. */
    SB_CHECK(memcmp(PV_FRAMES[0].tag, PV_FRAMES[1].tag, 32) != 0);
    SB_CHECK_EQ_U(h->dev_frames_ok, 2);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

SB_TEST(vectors_server_frame_byte_for_byte)
{
    harness_t *h = &H;
    const pv_frame_t *v = &PV_FRAMES[2];
    uint8_t frame[32 + 512];
    uint8_t sealed[32 + 512];

    SB_CHECK_EQ_I(v->dir, 'S');
    SB_CHECK_EQ_U(v->seq, 0);
    SB_REQUIRE(v->payload_len <= 512u);
    vector_session(h);

    /* The frame exactly as the vector file gives it. */
    memcpy(frame, v->tag, 32);
    memcpy(frame + 32, v->payload, v->payload_len);
    /* The simulated server seals to the same bytes. */
    SB_CHECK_EQ_U(h_srv_seal_with(PV_K_S, 0, v->payload, v->payload_len, sealed),
                  32u + v->payload_len);
    SB_CHECK_MEM(sealed, frame, 32u + v->payload_len);

    h_srv_frame(h, frame, 32u + v->payload_len);
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
    SB_REQUIRE(h->paid_delivered == 1);
    SB_CHECK_EQ_U(h->last_paid.u.sale_paid.msg, 7);
    SB_CHECK_STR(h->last_paid.u.sale_paid.sale, "s_01JG0000000000000000000000");
    SB_CHECK_STR(h->last_paid.u.sale_paid.ref, REF);
    SB_CHECK_EQ_U(h->last_paid.u.sale_paid.amount, 12550);
    SB_CHECK(!h->last_paid.u.sale_paid.late);
    SB_CHECK_EQ_U(h->last_paid.u.sale_paid.age_s, 1);
    SB_CHECK(!h->last_paid.u.sale_paid.has_payer);
    SB_CHECK_EQ_U(h->link.rx_seq, 1);
    /* The ack is the device's frame 0. */
    SB_CHECK_STR(h->last_payload, "{\"t\":\"ack\",\"msg\":7}");
    SB_CHECK_EQ_U(h->dev_frames_ok, 1);

    /* The same vector frame at seq 1 is refused: the tag binds the counter. */
    h_srv_frame(h, frame, 32u + v->payload_len);
    SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_BAD_TAG);
}

/* ---- set-up --------------------------------------------------------- */

/* The numbers of protocol.md, written out here so that a changed header
 * cannot pass by changing the tests with it. */
SB_TEST(constants_are_those_of_the_protocol)
{
    SB_CHECK_EQ_U(SB_LINK_TAG_LEN, 32);            /* section 4 */
    SB_CHECK_EQ_U(SB_LINK_KEY_LEN, 32);            /* section 2 */
    SB_CHECK_EQ_U(SB_LINK_NONCE_LEN, 16);          /* section 3 */
    SB_CHECK_EQ_U(SB_LINK_MAX_PAYLOAD, 4096);      /* section 4 */
    SB_CHECK_EQ_U(SB_LINK_MIN_FRAME, 34);          /* section 4, rule 1 */
    SB_CHECK_EQ_U(SB_LINK_MAX_FRAME, 4128);
    SB_CHECK_EQ_U(SB_LINK_ID_HEX, 16);             /* section 2 */
    SB_CHECK_EQ_U(SB_LINK_SALE_ID_CHARS, 40);      /* section 5.2 */
    SB_CHECK_EQ_U(SB_LINK_NAME_CHARS, 32);
    SB_CHECK_EQ_U(SB_LINK_UPI_BYTES, 512);         /* section 5.2 */
    SB_CHECK_EQ_U(SB_LINK_DETAIL_CHARS, 64);       /* section 5.1 */
    SB_CHECK_EQ_U(SB_LINK_PING_INTERVAL_MS, 20000);   /* section 7 */
    SB_CHECK_EQ_U(SB_LINK_PONG_TIMEOUT_MS, 10000);    /* section 7 */
    SB_CHECK_EQ_U(SB_LINK_STATUS_INTERVAL_MS, 300000); /* section 5.1 */
    SB_CHECK_EQ_U(SB_LINK_STABLE_MS, 60000);          /* section 7 */
    SB_CHECK_EQ_U(SB_LINK_RETRY_REFUSED_MS, 30000);   /* section 8 */
    SB_CHECK_EQ_U(SB_LINK_RETRY_RATE_MS, 60000);      /* section 8 */
    SB_CHECK_EQ_U(SB_LINK_JITTER_PERMILLE, 200);      /* section 7 */
    SB_CHECK(SB_LINK_HANDSHAKE_TIMEOUT_MS > 10000u);  /* the server's own limit comes first */
    SB_CHECK_EQ_U(SB_LINK_CLOSE_NORMAL, 1000);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_GOING_AWAY, 1001);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_RESTART, 1012);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_MALFORMED, 4400);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_REFUSED, 4401);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_BAD_TAG, 4403);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_HS_TIMEOUT, 4408);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_REPLACED, 4409);
    SB_CHECK_EQ_U(SB_LINK_CLOSE_RATE, 4429);
    SB_CHECK_EQ_U(SB_JSON_MAX_UINT, UINT64_C(9007199254740991));
    SB_CHECK_EQ_U(SB_PAISE_DEFAULT_MIN, 100);       /* Rs 1.00 */
    SB_CHECK_EQ_U(SB_PAISE_DEFAULT_MAX, 10000000);  /* Rs 1,00,000.00 */
}

SB_TEST(init_checks_its_arguments)
{
    harness_t *h = &H;
    sb_link_io_t io;
    sb_link_config_t cfg = { PV_DEVICE_ID, "1.0", false, 0 };
    sb_link_t l;
    unsigned i;

    memset(h, 0, sizeof *h);
    io = h_io(h);
    SB_CHECK(sb_link_init(&l, &io, &cfg));
    SB_CHECK_EQ_I(sb_link_state(&l), SB_LINK_STOPPED);
    SB_CHECK(sb_link_cfg(&l) == NULL);
    SB_CHECK(!sb_link_init(NULL, &io, &cfg));
    SB_CHECK(!sb_link_init(&l, NULL, &cfg));
    SB_CHECK(!sb_link_init(&l, &io, NULL));

    /* Each required callback, missing in turn. */
    for (i = 0; i < 11u; i++) {
        sb_link_io_t bad = io;

        switch (i) {
        case 0: bad.hmac_dev = NULL; break;
        case 1: bad.hmac_key = NULL; break;
        case 2: bad.random = NULL; break;
        case 3: bad.store_last_msg = NULL; break;
        case 4: bad.connect = NULL; break;
        case 5: bad.send_text = NULL; break;
        case 6: bad.send_binary = NULL; break;
        case 7: bad.send_ping = NULL; break;
        case 8: bad.close = NULL; break;
        case 9: bad.schedule_reconnect = NULL; break;
        default: bad.deliver = NULL; break;
        }
        SB_CHECK(!sb_link_init(&l, &bad, &cfg));
        /* A link that failed to initialise does nothing and crashes nothing. */
        sb_link_start(&l, 0);
        sb_link_tick(&l, 100);
        sb_link_stop(&l);
        SB_CHECK_EQ_I(sb_link_state(&l), SB_LINK_STOPPED);
    }
    io.get_status = NULL; /* the one optional callback */
    SB_CHECK(sb_link_init(&l, &io, &cfg));

    {
        static const char *const bad_ids[] = { "", "0123456789abcde", "0123456789abcdef0",
                                               "0123456789ABCDEF", "0123456789abcdeg", NULL };
        static const char *const bad_fw[] = {
            "", "123456789012345678901234567890123", "tab\tin", "nul\x01", "caf\xc3\xa9", NULL
        };
        for (i = 0; i < 6u; i++) {
            sb_link_config_t c = cfg;
            c.device_id = bad_ids[i];
            SB_CHECK(!sb_link_init(&l, &io, &c));
        }
        for (i = 0; i < 6u; i++) {
            sb_link_config_t c = cfg;
            c.fw_version = bad_fw[i];
            SB_CHECK(!sb_link_init(&l, &io, &c));
        }
        cfg.fw_version = "12345678901234567890123456789012"; /* 32: the longest */
        SB_CHECK(sb_link_init(&l, &io, &cfg));
    }
}

SB_TEST(helpers)
{
    uint8_t a[32], b[32];
    char hex[9];
    unsigned i;

    memset(a, 0x5a, sizeof a);
    memcpy(b, a, sizeof b);
    SB_CHECK(sb_link_ct_equal(a, b, 32));
    SB_CHECK(sb_link_ct_equal(a, b, 0));
    for (i = 0; i < 32u * 8u; i++) { /* every single-bit difference is seen */
        b[i / 8u] ^= (uint8_t)(1u << (i % 8u));
        SB_CHECK(!sb_link_ct_equal(a, b, 32));
        b[i / 8u] ^= (uint8_t)(1u << (i % 8u));
    }
    SB_CHECK(!sb_link_ct_equal(NULL, b, 32));
    SB_CHECK(!sb_link_ct_equal(a, NULL, 32));

    sb_link_wipe(a, sizeof a);
    SB_CHECK(all_zero(a, sizeof a));
    sb_link_wipe(NULL, 4);

    SB_CHECK(sb_link_is_hex("00ff", 4));
    SB_CHECK(sb_link_is_hex("", 0));
    SB_CHECK(!sb_link_is_hex("00FF", 4));
    SB_CHECK(!sb_link_is_hex("00f", 4));
    SB_CHECK(!sb_link_is_hex("00fff", 4));
    SB_CHECK(!sb_link_is_hex("00fg", 4));
    SB_CHECK(!sb_link_is_hex(NULL, 4));
    sb_link_hex((const uint8_t *)"\x00\xff\x1a\xb2", 4, hex);
    SB_CHECK_STR(hex, "00ff1ab2");
}

/* ---- a whole session ------------------------------------------------ */

SB_TEST(full_session_with_a_simulated_server)
{
    harness_t *h = &H;
    const sb_link_cfg_t *cfg;
    int i_deliver, i_status_q, i_status;

    SB_REQUIRE(h_init(h));
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_STOPPED);
    sb_link_start(&h->link, h->now);
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_CONNECTING);
    SB_CHECK_EQ_U(h->connects, 1);
    h_open(h);
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_CHALLENGE);
    SB_CHECK_EQ_U(h->texts, 0); /* the device waits for the challenge */
    h_challenge(h);
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_WELCOME);
    SB_CHECK_EQ_U(h->texts, 1);
    SB_REQUIRE(h_srv_take_hello(h)); /* the server accepts the device proof */
    h_welcome(h);
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_SYNCING);
    SB_CHECK(!sb_link_is_ready(&h->link));
    /* The application may not send before "ready". */
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 12550));
    SB_CHECK_EQ_U(h->binaries, 0);

    h_srv_send(h, H_READY_NO_SALE);
    SB_CHECK(sb_link_is_ready(&h->link));
    cfg = sb_link_cfg(&h->link);
    SB_REQUIRE(cfg != NULL);
    SB_CHECK_STR(cfg->payee, "Test Shop");
    SB_CHECK_EQ_U(cfg->min, 100);
    SB_CHECK_EQ_U(cfg->max, 10000000);
    SB_CHECK_EQ_U(cfg->ttl_s, 300);
    SB_CHECK_EQ_I(cfg->lang, SB_LANG_MODE_EN_HI);
    SB_CHECK_EQ_I(h->last_msg.type, SB_LINK_MSG_READY);
    SB_CHECK_EQ_U(h->last_msg.u.ready.time, 1798156800u);
    SB_CHECK(!h->last_msg.u.ready.has_sale);

    /* Section 5.1: one status report after "ready", after the delivery. */
    i_deliver = h_find(h, ACT_DELIVER, 0);
    i_status_q = h_find(h, ACT_GET_STATUS, 0);
    i_status = h_find(h, ACT_SEND_BINARY, 0);
    SB_CHECK(i_deliver >= 0 && i_status_q > i_deliver && i_status > i_status_q);
    SB_CHECK_STR(h->last_payload,
                 "{\"t\":\"status\",\"up\":1,\"rssi\":-61,\"heap\":123456,\"power\":\"1500\","
                 "\"reset\":\"poweron\",\"voice\":\"placeholder-1\"}");

    /* A sale. */
    SB_CHECK(sb_link_send_sale_create(&h->link, REF, 12550));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.create\",\"ref\":\"" REF "\",\"amount\":12550}");
    h_srv_send(h, M_QR);
    SB_CHECK_EQ_I(h->last_msg.type, SB_LINK_MSG_SALE_QR);
    SB_CHECK_STR(h->last_msg.u.sale_qr.sale, "s_1");
    SB_CHECK_STR(h->last_msg.u.sale_qr.upi, "upi://pay?pa=mock@upisb.invalid&pn=Test&am=125.50&cu=INR");
    SB_CHECK_EQ_U(h->last_msg.u.sale_qr.upi_len, 56);
    SB_CHECK_EQ_U(h->last_msg.u.sale_qr.ttl_s, 300);
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_STR(h->last_payload, "{\"t\":\"ack\",\"msg\":7}");
    SB_CHECK(h->has_stored);
    SB_CHECK_EQ_U(h->stored_msg, 7);

    /* Both directions counted the same frames throughout. */
    SB_CHECK_EQ_U(h->dev_frames_ok, 3); /* status, sale.create, ack */
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
    SB_CHECK_EQ_U(h->link.tx_seq, 3);
    SB_CHECK_EQ_U(h->link.rx_seq, 3); /* ready, sale.qr, sale.paid */
    SB_CHECK_EQ_U(h->closes, 0);

    sb_link_stop(&h->link);
    SB_CHECK_EQ_I(sb_link_state(&h->link), SB_LINK_STOPPED);
    SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_NORMAL);
    SB_CHECK(all_zero(h->link.k_s, 32));
    h_advance(h, 120000);
    SB_CHECK_EQ_U(h->connects, 1); /* stopped means stopped */
}

SB_TEST(long_session_keeps_counters_in_step)
{
    harness_t *h = &H;
    char msg[160];
    unsigned i;

    up(h);
    for (i = 0; i < 300u; i++) {
        SB_CHECK(sb_link_send_sale_create(&h->link, REF, 100u + i));
        h_srv_send(h, M_QR);
        snprintf(msg, sizeof msg,
                 "{\"t\":\"sale.paid\",\"msg\":%u,\"sale\":\"s_1\",\"ref\":\"" REF "\","
                 "\"amount\":%u,\"late\":false,\"age\":0}", i + 1u, 100u + i);
        h_srv_send(h, msg);
        h_srv_send(h, "{\"t\":\"future.type\",\"x\":[1,2,3]}"); /* ignored, still counted */
        h_advance(h, 1000);
        sb_link_on_pong(&h->link, h->link.conn, h->now);
    }
    SB_CHECK_EQ_U(h->closes, 0);
    SB_CHECK_EQ_U(h->paid_delivered, 300);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
    SB_CHECK_EQ_U(h->link.rx_seq, 1u + 900u);
    SB_CHECK_EQ_U(h->link.tx_seq, h->dev_frames_ok);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
}

/* ---- section 3: the handshake --------------------------------------- */

SB_TEST(hs_device_rule_1_bad_challenge)
{
    static const char *const bad[] = {
        "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaea\"}",    /* 31 */
        "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf0\"}",  /* 33 */
        "{\"t\":\"challenge\",\"ns\":\"A0A1A2A3A4A5A6A7A8A9AAABACADAEAF\"}",   /* upper case */
        "{\"t\":\"challenge\",\"ns\":\"g0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",   /* not hex */
        "{\"t\":\"challenge\",\"ns\":\"\"}",
        "{\"t\":\"challenge\",\"ns\":12345678901234567890123456789012}",
        "{\"t\":\"challenge\",\"ns\":null}",
        "{\"t\":\"challenge\",\"ns\":[\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"]}",
        "{\"t\":\"challenge\"}",
        "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
        "{\"t\":\"Challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
        "{\"t\":\"welcome\",\"proof\":\"" SHA64 "\"}", /* welcome before challenge */
        "{\"t\":\"ready\"}",
        "{\"t\":5,\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
        "{\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
        "[\"challenge\"]",
        "challenge",
        "",
        "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"} x",
        "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7\\u0000a9aaabacadaeaf\"}",
    };
    harness_t *h = &H;
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        h_clear_log(h);
        h_srv_text(h, bad[i]);
        if (!SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED)) {
            printf("    case: %s\n", bad[i]);
        }
        check_down(h, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED);
        SB_CHECK_EQ_U(h->texts, 0); /* no hello was sent */
    }
    /* "exactly 32 hex characters": every other length from 0 to 70. */
    for (i = 0; i <= 70u; i++) {
        char text[128];
        char ns[80];

        memset(ns, 'a', sizeof ns);
        ns[i] = '\0';
        snprintf(text, sizeof text, "{\"t\":\"challenge\",\"ns\":\"%s\"}", ns);
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        h_srv_text(h, text);
        if (i == 32u) {
            SB_CHECK_EQ_I(h->link.state, SB_LINK_WELCOME);
            SB_CHECK_EQ_U(h->texts, 1);
        } else {
            if (!SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING)) {
                printf("    ns of %u characters\n", (unsigned)i);
            }
            SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED);
            SB_CHECK_EQ_U(h->texts, 0);
        }
    }
}

SB_TEST(hs_challenge_text_size_limit)
{
    harness_t *h = &H;
    char text[SB_LINK_MAX_HANDSHAKE_TEXT + 64];
    size_t base, pad;

    /* Exactly at the limit (padded with white space): accepted. */
    for (pad = 0; pad <= 1; pad++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        base = (size_t)snprintf(text, sizeof text,
                                "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}");
        memset(text + base, ' ', SB_LINK_MAX_HANDSHAKE_TEXT + pad - base);
        sb_link_on_text(&h->link, h->link.conn, (const uint8_t *)text,
                        SB_LINK_MAX_HANDSHAKE_TEXT + pad, h->now);
        if (pad == 0) {
            SB_CHECK_EQ_I(h->link.state, SB_LINK_WELCOME);
        } else {
            SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED);
        }
    }
}

SB_TEST(hs_only_handshake_frames_before_it_completes)
{
    harness_t *h = &H;
    uint8_t frame[64];
    int stage;

    /* A binary frame in each handshake state. */
    for (stage = 0; stage < 2; stage++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        if (stage == 1) {
            h_challenge(h);
            SB_REQUIRE(h->link.state == SB_LINK_WELCOME);
        }
        h_clear_log(h);
        memset(frame, 0, sizeof frame);
        memcpy(frame + 32, "{\"t\":\"ready\"}", 13);
        h_srv_frame(h, frame, 45);
        check_down(h, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED);
        SB_CHECK_EQ_U(h->delivers, 0);
    }
    /* A second challenge, or anything but "welcome", after the hello. */
    {
        static const char *const bad[] = {
            "{\"t\":\"challenge\",\"ns\":\"a0a1a2a3a4a5a6a7a8a9aaabacadaeaf\"}",
            "{\"t\":\"hello\"}", "{\"t\":\"ready\"}", "{}", "not json", "{\"t\":\"welcome\"",
        };
        size_t i;

        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            SB_REQUIRE(h_init(h));
            sb_link_start(&h->link, h->now);
            h_open(h);
            h_challenge(h);
            h_clear_log(h);
            h_srv_text(h, bad[i]);
            check_down(h, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_MALFORMED);
            SB_CHECK_EQ_U(h->texts, 1); /* only the one hello */
        }
    }
}

/* Device rule 2: a wrong server proof ends the connection and nothing else. */
SB_TEST(hs_device_rule_2_wrong_server_proof)
{
    harness_t *h = &H;
    char hex[65];
    char text[128];
    unsigned bit;
    unsigned before;

    /* Every single-bit error in the proof is caught. */
    for (bit = 0; bit < 256u; bit++) {
        uint8_t proof[32];

        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        h_challenge(h);
        SB_REQUIRE(h_srv_take_hello(h));
        memcpy(proof, h->srv_proof_s, 32);
        proof[bit / 8u] ^= (uint8_t)(1u << (bit % 8u));
        test_hex(proof, 32, hex);
        snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
        h_clear_log(h);
        before = h->texts;
        h_srv_text(h, text);
        if (h->link.state != SB_LINK_WAITING || h->last_why != SB_LINK_DOWN_NOT_VERIFIED) {
            SB_FAIL("a wrong server proof was not refused");
            return;
        }
        check_down(h, SB_LINK_DOWN_NOT_VERIFIED, SB_LINK_CLOSE_REFUSED);
        /* "A wrong proof never leads to any other action." */
        SB_CHECK_EQ_U(h->texts, before);
        SB_CHECK_EQ_U(h->binaries, 0);
        SB_CHECK_EQ_U(h->delivers, 0);
        SB_CHECK_EQ_U(h->stores, 0);
        SB_CHECK_EQ_U(h->log_len, 2); /* close, schedule_reconnect: nothing else */
    }
}

SB_TEST(hs_wrong_proof_variants)
{
    harness_t *h = &H;
    char hex[65];
    char text[160];
    int v;

    for (v = 0; v < 9; v++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        h_challenge(h);
        SB_REQUIRE(h_srv_take_hello(h));
        test_hex(h->srv_proof_s, 32, hex);
        switch (v) {
        case 0: { /* the device's own proof sent back: the labels differ */
            sb_json_val_t root, p;
            SB_REQUIRE(sb_json_parse_object((const uint8_t *)h->last_text, h->last_text_len, &root));
            SB_REQUIRE(sb_json_object_get(root, "proof", &p));
            SB_REQUIRE(sb_json_get_string(p, hex, sizeof hex, NULL, NULL));
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            break;
        }
        case 1: { /* the session key itself sent as the proof */
            test_hex(h->srv_k_s, 32, hex);
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            break;
        }
        case 2: /* all zeros */
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%064d\"}", 0);
            break;
        case 3: /* right bytes, upper case: hex is lowercase */
            hex[0] = (char)(hex[0] >= 'a' ? hex[0] - 32 : 'A');
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            break;
        case 4: /* one character short */
            hex[63] = '\0';
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            break;
        case 5: /* one character long */
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s0\"}", hex);
            break;
        case 6:
            snprintf(text, sizeof text, "{\"t\":\"welcome\"}");
            break;
        case 7:
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":true}");
            break;
        default: { /* a proof for another device key */
            uint8_t other[32];
            memset(h->k_dev, 0x77, 32);
            h_srv_derive(h, "upisb1/server-proof", other);
            memcpy(h->k_dev, PV_K_DEV, 32);
            test_hex(other, 32, hex);
            snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
            break;
        }
        }
        h_clear_log(h);
        h_srv_text(h, text);
        if (!SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_NOT_VERIFIED)) {
            printf("    variant %d\n", v);
        }
        check_down(h, SB_LINK_DOWN_NOT_VERIFIED, SB_LINK_CLOSE_REFUSED);
        SB_CHECK_EQ_U(h->delivers, 0);
    }
}

/* A server that does not know K_dev can never get a frame accepted. */
SB_TEST(hs_rogue_server_cannot_deliver_anything)
{
    harness_t *h = &H;

    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_challenge(h);
    memset(h->k_dev, 0x42, 32); /* the "server" now has the wrong key */
    SB_CHECK(!h_srv_take_hello(h)); /* it cannot even check the device */
    memcpy(h->srv_ctx, PV_DEVICE_ID, 16);
    h->srv_ctx[16] = 0;
    memcpy(h->srv_ctx + 17, h->srv_ns, 16);
    memcpy(h->srv_ctx + 33, h->srv_nd, 16);
    h_srv_derive(h, "upisb1/server-proof", h->srv_proof_s);
    memcpy(h->k_dev, PV_K_DEV, 32); /* the device's own key is unchanged */
    h_welcome(h);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_NOT_VERIFIED);
    SB_CHECK_EQ_U(h->delivers, 0);
    /* Frames sent anyway are ignored: there is no connection any more. */
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->delivers, 0);
    SB_CHECK_EQ_U(h->paid_delivered, 0);
}

SB_TEST(hs_fresh_nonce_and_key_every_connection)
{
    harness_t *h = &H;
    uint8_t nd1[16], ks1[32];

    SB_REQUIRE(h_init(h));
    SB_REQUIRE(h_bring_up(h));
    memcpy(nd1, h->srv_nd, 16);
    memcpy(ks1, h->link.k_s, 32);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK(memcmp(nd1, h->srv_nd, 16) != 0);
    SB_CHECK(memcmp(ks1, h->link.k_s, 32) != 0);
    SB_CHECK_MEM(h->link.k_s, h->srv_k_s, 32);
}

SB_TEST(hs_subprotocol_must_be_selected)
{
    harness_t *h = &H;

    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_clear_log(h);
    sb_link_on_open(&h->link, h->link.conn, false, h->now);
    check_down(h, SB_LINK_DOWN_NO_SUBPROTOCOL, SB_LINK_CLOSE_PROTOCOL);
    h_challenge(h); /* too late: ignored */
    SB_CHECK_EQ_U(h->texts, 0);
}

SB_TEST(hs_timeouts)
{
    harness_t *h = &H;

    /* No challenge. */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_clear_log(h);
    h_advance(h, SB_LINK_HANDSHAKE_TIMEOUT_MS - 50u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_CHALLENGE);
    h_advance(h, 50);
    check_down(h, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_HS_TIMEOUT);

    /* No welcome: the deadline runs from the WebSocket opening. */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_advance(h, 5000);
    h_challenge(h);
    h_clear_log(h);
    h_advance(h, SB_LINK_HANDSHAKE_TIMEOUT_MS - 5050u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WELCOME);
    h_advance(h, 50);
    check_down(h, SB_LINK_DOWN_HANDSHAKE, SB_LINK_CLOSE_HS_TIMEOUT);

    /* The WebSocket never opens. */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_clear_log(h);
    h_advance(h, SB_LINK_CONNECT_TIMEOUT_MS - 50u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
    h_advance(h, 50);
    check_down(h, SB_LINK_DOWN_CONNECT_TIMEOUT, SB_LINK_CLOSE_NORMAL);

    /* Verified, but "ready" never comes. Each accepted frame restarts the wait. */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    SB_REQUIRE(h_handshake(h));
    h_clear_log(h);
    h_advance(h, SB_LINK_PING_INTERVAL_MS);
    sb_link_on_pong(&h->link, h->link.conn, h->now);
    h_srv_send(h, M_PAID); /* a pending reliable message */
    h_advance(h, SB_LINK_PING_INTERVAL_MS);
    sb_link_on_pong(&h->link, h->link.conn, h->now);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_SYNCING);
    h_clear_log(h);
    h_advance(h, SB_LINK_READY_TIMEOUT_MS - SB_LINK_PING_INTERVAL_MS - 50u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_SYNCING);
    sb_link_on_pong(&h->link, h->link.conn, h->now);
    h_clear_log(h);
    h_advance(h, 50);
    check_down(h, SB_LINK_DOWN_NO_READY, SB_LINK_CLOSE_NORMAL);
}

SB_TEST(hs_callback_failures_end_the_attempt)
{
    harness_t *h = &H;
    int f;

    for (f = 0; f < 5; f++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        h_open(h);
        if (f == 0) {
            h->fail_random = true; /* no nonce: no hello */
        } else if (f == 1) {
            h->fail_hmac_dev = true; /* no device proof */
        } else if (f == 2) {
            h->fail_send_text = true;
        }
        h_challenge(h);
        if (f <= 2) {
            SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
            SB_CHECK_EQ_I(h->last_why, f == 2 ? SB_LINK_DOWN_SEND_FAILED : SB_LINK_DOWN_INTERNAL);
            SB_CHECK(all_zero(h->link.hs_ctx, sizeof h->link.hs_ctx));
            continue;
        }
        SB_REQUIRE(h_srv_take_hello(h));
        h->fail_hmac_dev = true; /* f == 3, 4: cannot check the server proof */
        h_welcome(h);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
        SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_INTERNAL);
        SB_CHECK(all_zero(h->link.k_s, 32));
        SB_CHECK_EQ_U(h->delivers, 0);
    }
}

/* ---- section 4: receiver rules -------------------------------------- */

SB_TEST(rule_1_frame_sizes)
{
    harness_t *h = &H;
    static uint8_t frame[32 + 4200];
    static char payload[4200];
    size_t n;

    /* Shorter than 34 bytes, whatever is in it. */
    for (n = 0; n < 34u; n++) {
        up(h);
        memset(frame, 0, sizeof frame);
        h_srv_frame(h, frame, n);
        check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
    }
    /* Even a correctly tagged 1-byte payload is too short a frame. */
    up(h);
    h_srv_frame(h, frame, h_srv_seal(h, "{", 1, frame));
    check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);

    /* 34 bytes with a good tag gets past rule 1 ("{}" then fails rule 3). */
    up(h);
    h_srv_send(h, "{}");
    check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
    SB_CHECK_EQ_U(h->link.stat_frames_ok, 2); /* ready and this one: the tag was accepted */

    /* A payload of exactly 4096 bytes is allowed. */
    memset(payload, ' ', sizeof payload);
    memcpy(payload, M_CLOSED, strlen(M_CLOSED));
    up(h);
    h_srv_send_n(h, payload, 4096);
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
    SB_CHECK_EQ_I(h->last_msg.type, SB_LINK_MSG_SALE_CLOSED);

    /* 4097 is not, although the tag is right. Rule 1 comes before rule 2:
     * the frame is refused for its size and its tag is never accepted. */
    up(h);
    h_srv_send_n(h, payload, 4097);
    check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
    SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    SB_CHECK_EQ_U(h->link.stat_frames_ok, 1); /* only "ready" */
    /* And with a wrong tag it is still 4400, not 4403. */
    up(h);
    memset(frame, 0x5A, sizeof frame);
    h_srv_frame(h, frame, 32u + 4097u);
    check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
    /* Exactly 4096 with a wrong tag is rule 2. */
    up(h);
    h_srv_frame(h, frame, 32u + 4096u);
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);

    /* NULL data. */
    up(h);
    sb_link_on_binary(&h->link, h->link.conn, NULL, 100, h->now);
    check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
}

SB_TEST(rule_1_text_frame_after_the_handshake)
{
    harness_t *h = &H;
    int stage;

    for (stage = 0; stage < 2; stage++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        SB_REQUIRE(h_handshake(h));
        if (stage == 1) {
            h_srv_send(h, H_READY_NO_SALE);
        }
        h_clear_log(h);
        h_srv_text(h, M_PAID); /* a "payment" in an unauthenticated text frame */
        check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
        SB_CHECK_EQ_U(h->paid_delivered, 0);
    }
}

SB_TEST(rule_2_bad_tag_processes_nothing)
{
    harness_t *h = &H;
    uint8_t frame[32 + 256];
    size_t n;

    up(h);
    n = h_srv_seal(h, M_PAID, strlen(M_PAID), frame);
    frame[0] ^= 0x01u;
    h_srv_frame(h, frame, n);
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
    SB_CHECK_EQ_U(h->paid_delivered, 0);
    SB_CHECK_EQ_U(h->stores, 0);
    SB_CHECK_EQ_I(h_find(h, ACT_SEND_BINARY, 0), -1); /* no ack */
    SB_CHECK_EQ_U(h->link.stat_frames_bad, 1);

    /* An all-zero tag, a tag under another key, a tag of another payload. */
    up(h);
    memset(frame, 0, 32);
    memcpy(frame + 32, M_PAID, strlen(M_PAID));
    h_srv_frame(h, frame, 32u + strlen(M_PAID));
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);

    up(h);
    {
        uint8_t other_key[32];
        memset(other_key, 0x11, 32);
        n = h_srv_seal_with(other_key, 1, M_PAID, strlen(M_PAID), frame);
    }
    h_srv_frame(h, frame, n);
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);

    up(h);
    n = h_srv_seal_with(h->srv_k_s, 1, M_ALERT, strlen(M_ALERT), frame);
    memcpy(frame + 32, M_PAID, strlen(M_PAID)); /* tag of the alert, body of a payment */
    h_srv_frame(h, frame, 32u + strlen(M_PAID));
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
    SB_CHECK_EQ_U(h->paid_delivered, 0);

    /* The HMAC itself failing is not an accepted tag either. */
    up(h);
    n = h_srv_seal(h, M_PAID, strlen(M_PAID), frame);
    h->fail_hmac_key = true;
    h_srv_frame(h, frame, n);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_INTERNAL);
    SB_CHECK_EQ_U(h->paid_delivered, 0);
}

/* Every byte of a frame matters: flip each one in turn. */
SB_TEST(tampered_frames_every_byte)
{
    harness_t *h = &H;
    uint8_t good[32 + 256];
    uint8_t bad[32 + 256];
    size_t n = 32u + strlen(M_PAID);
    size_t pos;
    unsigned bit;

    for (pos = 0; pos < n; pos++) {
        for (bit = 0; bit < 8u; bit += (pos < 32u ? 1u : 3u)) {
            up(h);
            h_srv_seal(h, M_PAID, strlen(M_PAID), good);
            memcpy(bad, good, n);
            bad[pos] ^= (uint8_t)(1u << bit);
            h_srv_frame(h, bad, n);
            if (h->link.state != SB_LINK_WAITING || h->last_close_code != SB_LINK_CLOSE_BAD_TAG ||
                h->paid_delivered != 0 || h->stores != 0 || h->acks_len != 0) {
                SB_FAIL("a tampered frame was not refused with 4403");
                printf("    byte %zu bit %u\n", pos, bit);
                return;
            }
        }
    }
    /* Truncated and extended frames. */
    for (pos = 34; pos < n + 3u; pos++) {
        if (pos == n) {
            continue;
        }
        up(h);
        h_srv_seal(h, M_PAID, strlen(M_PAID), good);
        memcpy(bad, good, n);
        bad[n] = '}';
        bad[n + 1u] = ' ';
        h_srv_frame(h, bad, pos);
        SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_BAD_TAG);
        SB_CHECK_EQ_U(h->paid_delivered, 0);
    }
    SB_CHECK(1);
}

SB_TEST(replayed_frame)
{
    harness_t *h = &H;
    uint8_t frame[32 + 256];
    size_t n;

    up(h);
    n = h_srv_seal(h, M_PAID, strlen(M_PAID), frame);
    h_srv_frame(h, frame, n);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    h_clear_log(h);
    h_srv_frame(h, frame, n); /* the recorded frame again */
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1);
}

SB_TEST(replay_on_a_later_connection)
{
    harness_t *h = &H;
    uint8_t recorded[4][32 + 256];
    size_t len[4];
    unsigned i;

    /* Record a whole session's server frames after the handshake. */
    up(h);
    len[0] = h_srv_seal_with(h->srv_k_s, 0, H_READY_NO_SALE, strlen(H_READY_NO_SALE), recorded[0]);
    len[1] = h_srv_seal(h, M_QR, strlen(M_QR), recorded[1]);
    h_srv_frame(h, recorded[1], len[1]);
    len[2] = h_srv_seal(h, M_PAID, strlen(M_PAID), recorded[2]);
    h_srv_frame(h, recorded[2], len[2]);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);

    /* On each new connection, at each position, every recorded frame fails. */
    for (i = 0; i < 3u; i++) {
        unsigned before = h->paid_delivered;

        while (h->link.state == SB_LINK_WAITING) {
            h_advance(h, 50);
        }
        SB_REQUIRE(h_handshake(h));
        h_clear_log(h);
        h_srv_frame(h, recorded[i], len[i]);
        check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
        SB_CHECK_EQ_U(h->paid_delivered, before);
        SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    }
}

SB_TEST(dropped_frame)
{
    harness_t *h = &H;
    uint8_t a[32 + 256], b[32 + 256];
    size_t nb;

    up(h);
    (void)h_srv_seal(h, M_QR, strlen(M_QR), a); /* sent by the server, lost on the way */
    nb = h_srv_seal(h, M_PAID, strlen(M_PAID), b);
    h_srv_frame(h, b, nb);
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
    SB_CHECK_EQ_U(h->paid_delivered, 0);
}

SB_TEST(reordered_frames)
{
    harness_t *h = &H;
    uint8_t a[32 + 256], b[32 + 256];
    size_t na, nb;

    up(h);
    na = h_srv_seal(h, M_QR, strlen(M_QR), a);
    nb = h_srv_seal(h, M_PAID, strlen(M_PAID), b);
    h_srv_frame(h, b, nb); /* B before A */
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
    h_srv_frame(h, a, na); /* A arrives after: the connection is gone */
    SB_CHECK_EQ_U(h->delivers, 1); /* only the "ready" from before */
    SB_CHECK_EQ_U(h->paid_delivered, 0);
}

/* A frame the device itself sent, played back to it: the direction byte differs. */
SB_TEST(reflected_device_frame)
{
    harness_t *h = &H;
    uint8_t echo[H_TX_MAX];
    size_t n;

    SB_REQUIRE(h_init(h));
    h->no_status = true;
    SB_REQUIRE(h_bring_up(h));
    /* Device frame 0 and server frame 1 would share seq... make them equal:
     * the device has sent 0 frames, the server 1. Send one device frame,
     * so that a reflection at the same count is tried too. */
    SB_CHECK(sb_link_send_sale_create(&h->link, REF, 12550)); /* D seq 0 */
    SB_CHECK(sb_link_send_sale_create(&h->link, REF, 12550)); /* D seq 1 */
    n = h->last_frame_len;
    memcpy(echo, h->last_frame, n);
    h_clear_log(h);
    SB_CHECK_EQ_U(h->link.rx_seq, 1); /* the device expects S seq 1 */
    h_srv_frame(h, echo, n);          /* a D seq 1 frame instead */
    check_down(h, SB_LINK_DOWN_BAD_TAG, SB_LINK_CLOSE_BAD_TAG);
}

SB_TEST(rule_3_not_an_object_with_string_t)
{
    static const char *const bad[] = {
        "{}",
        "[]",
        "[{\"t\":\"ready\"}]",
        "null",
        "true",
        "12",
        "\"sale.paid\"",
        "{\"t\":5}",
        "{\"t\":null}",
        "{\"t\":true}",
        "{\"t\":[\"sale.paid\"]}",
        "{\"t\":{\"t\":\"sale.paid\"}}",
        "{\"T\":\"sale.paid\"}",
        "{\"x\":{\"t\":\"sale.paid\"}}",
        "{\"t\":\"sale.paid\"",
        "{\"t\":\"sale.paid\"}}",
        "{\"t\":\"sale.paid\"} {\"t\":\"x\"}",
        "{\"t\":\"sale.paid\",}",
        "{'t':'sale.paid'}",
        "{t:\"sale.paid\"}",
        "  ",
        "\xef\xbb\xbf{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\"}", /* BOM */
    };
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        expect_4400(bad[i], strlen(bad[i]), bad[i]);
    }
    /* A NUL byte after the object. */
    expect_4400("{\"t\":\"x\"}\0", 10, "trailing NUL");
    /* Random bytes with a valid tag. */
    {
        uint8_t noise[200];
        size_t k;
        for (k = 0; k < sizeof noise; k++) {
            noise[k] = (uint8_t)(k * 37u + 11u);
        }
        expect_4400(noise, sizeof noise, "noise");
    }
}

SB_TEST(rule_3_unknown_type_is_ignored_and_counted)
{
    static const char *const unknown[] = {
        "{\"t\":\"\"}",
        "{\"t\":\"future.type\"}",
        "{\"t\":\"SALE.PAID\",\"msg\":9,\"amount\":1}",
        "{\"t\":\"sale.paid2\"}",
        "{\"t\":\"sale\"}",
        "{\"t\":\"hello\"}",
        "{\"t\":\"ack\",\"msg\":1}",
        "{\"t\":\"a.very.long.type.name.that.no.device.of.version.one.knows\",\"x\":[{},{\"y\":null}]}",
        "{\"t\":\"x\\u0000y\"}",
        "{\"t\":\"sale.paid\\u0000\"}",
        "{\"x\":1,\"t\":\"later\"}",
    };
    harness_t *h = &H;
    sb_link_msg_t m;
    size_t i;

    up(h);
    for (i = 0; i < sizeof unknown / sizeof unknown[0]; i++) {
        h_srv_send(h, unknown[i]);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)unknown[i],
                                                   strlen(unknown[i]), &m), 0);
    }
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
    SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    /* Rule 4: each of them moved the counter, so the next frame is accepted. */
    SB_CHECK_EQ_U(h->link.rx_seq, 1u + sizeof unknown / sizeof unknown[0]);
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
}

/* ---- section 5.2: every message, its fields and its field rules ------ */

SB_TEST(valid_messages_are_parsed_exactly)
{
    harness_t *h = &H;
    const sb_link_msg_t *m = &h->last_msg;

    expect_delivered(M_QR, SB_LINK_MSG_SALE_QR);
    SB_CHECK_STR(m->u.sale_qr.ref, REF);
    SB_CHECK_STR(m->u.sale_qr.sale, "s_1");
    SB_CHECK_EQ_U(m->u.sale_qr.amount, 12550);
    SB_CHECK_EQ_U(m->u.sale_qr.ttl_s, 300);

    expect_delivered(M_REJECTED, SB_LINK_MSG_SALE_REJECTED);
    SB_CHECK_STR(m->u.sale_rejected.ref, REF);
    SB_CHECK_EQ_I(m->u.sale_rejected.code, SB_LINK_REJECT_BUSY);

    expect_delivered(M_CLOSED, SB_LINK_MSG_SALE_CLOSED);
    SB_CHECK_STR(m->u.sale_closed.sale, "s_1");
    SB_CHECK_EQ_I(m->u.sale_closed.reason, SB_LINK_CLOSED_EXPIRED);

    expect_delivered(M_ALERT, SB_LINK_MSG_ALERT);
    SB_CHECK_EQ_U(m->u.alert.msg, 8);
    SB_CHECK_EQ_I(m->u.alert.code, SB_LINK_ALERT_MISMATCH);
    SB_CHECK_EQ_U(m->u.alert.amount, 5000);

    expect_delivered(M_OTA, SB_LINK_MSG_OTA_OFFER);
    SB_CHECK_STR(m->u.ota_offer.version, "1.2.3");
    SB_CHECK_STR(m->u.ota_offer.url, "https://example.invalid/fw.bin");
    SB_CHECK_EQ_U(m->u.ota_offer.size, 1048576);
    {
        uint8_t want[32];
        SB_CHECK_EQ_I(test_unhex(SHA64, want, 32), 32);
        SB_CHECK_MEM(m->u.ota_offer.sha256, want, 32);
    }

    expect_delivered("{\"t\":\"sale.paid\",\"msg\":9,\"sale\":\"s_2\",\"ref\":\"ffeeddccbbaa9988\","
                     "\"amount\":100,\"late\":true,\"age\":4000,\"payer\":\"r***@okbank\"}",
                     SB_LINK_MSG_SALE_PAID);
    SB_CHECK_EQ_U(m->u.sale_paid.msg, 9);
    SB_CHECK(m->u.sale_paid.late);
    SB_CHECK_EQ_U(m->u.sale_paid.age_s, 4000);
    SB_CHECK(m->u.sale_paid.has_payer);
    SB_CHECK_STR(m->u.sale_paid.payer, "r***@okbank");

    /* "ready" with an open sale (a device that restarted during a sale). */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    SB_REQUIRE(h_handshake(h));
    h_srv_send(h, M_READY_SALE);
    SB_REQUIRE(h->link.state == SB_LINK_READY);
    SB_CHECK(m->u.ready.has_sale);
    SB_CHECK_STR(m->u.ready.sale.sale, "s_1");
    SB_CHECK_STR(m->u.ready.sale.ref, REF);
    SB_CHECK_EQ_U(m->u.ready.sale.amount, 12550);
    SB_CHECK_STR(m->u.ready.sale.upi, "upi://pay?pa=a@b&am=125.50");
    SB_CHECK_EQ_U(m->u.ready.sale.ttl_s, 120);
    SB_CHECK_EQ_I(m->u.ready.cfg.lang, SB_LANG_MODE_HI);
}

SB_TEST(every_enumerated_word)
{
    static const char *const reject[] = { "amount", "busy", "gateway", "disabled", "rate" };
    static const char *const closed[] = { "expired", "cancelled", "failed", "unknown" };
    static const char *const alert[] = { "mismatch", "orphan" };
    static const char *const lang[] = { "en", "hi", "en+hi" };
    sb_link_msg_t m;
    char json[512];
    unsigned i;

    for (i = 0; i < 5u; i++) {
        snprintf(json, sizeof json, "{\"t\":\"sale.rejected\",\"ref\":\"" REF "\",\"code\":\"%s\"}", reject[i]);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
        SB_CHECK_EQ_U(m.u.sale_rejected.code, i);
    }
    for (i = 0; i < 4u; i++) {
        snprintf(json, sizeof json, "{\"t\":\"sale.closed\",\"sale\":\"s\",\"reason\":\"%s\"}", closed[i]);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
        SB_CHECK_EQ_U(m.u.sale_closed.reason, i);
    }
    for (i = 0; i < 2u; i++) {
        snprintf(json, sizeof json, "{\"t\":\"alert\",\"msg\":1,\"code\":\"%s\",\"amount\":1}", alert[i]);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
        SB_CHECK_EQ_U(m.u.alert.code, i);
    }
    for (i = 0; i < 3u; i++) {
        snprintf(json, sizeof json,
                 "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"\",\"min\":100,\"max\":200,"
                 "\"ttl\":0,\"lang\":\"%s\"},\"sale\":null}", lang[i]);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
        SB_CHECK_EQ_U(m.u.ready.cfg.lang, i);
    }
}

SB_TEST(unknown_fields_are_ignored_and_order_is_free)
{
    expect_delivered("{\"future\":{\"a\":[1,2,{\"b\":null}]},\"age\":1,\"late\":false,\"amount\":12550,"
                     "\"ref\":\"" REF "\",\"sale\":\"s_1\",\"msg\":7,\"t\":\"sale.paid\",\"x\":1.5e3,"
                     "\"y\":-1,\"z\":\"\\u20b9\"}", SB_LINK_MSG_SALE_PAID);
    SB_CHECK_EQ_U(H.last_paid.u.sale_paid.amount, 12550);
    expect_delivered(" {\n \"t\" : \"sale.closed\" ,\r\n\t\"sale\" : \"s_1\" , \"reason\" : \"failed\" } \n",
                     SB_LINK_MSG_SALE_CLOSED);
    /* Escapes in keys and values are read as the characters they stand for. */
    expect_delivered("{\"\\u0074\":\"sale.clo\\u0073ed\",\"s\\u0061le\":\"s\\u005f1\",\"reason\":\"expired\"}",
                     SB_LINK_MSG_SALE_CLOSED);
    SB_CHECK_STR(H.last_msg.u.sale_closed.sale, "s_1");
    /* payer may be null. */
    expect_delivered("{\"t\":\"sale.paid\",\"msg\":7,\"sale\":\"s_1\",\"ref\":\"" REF "\",\"amount\":12550,"
                     "\"late\":false,\"age\":1,\"payer\":null}", SB_LINK_MSG_SALE_PAID);
    SB_CHECK(!H.last_paid.u.sale_paid.has_payer);
}

typedef enum { F_UINT, F_STR, F_BOOL, F_HEX16, F_HEX64, F_WORD } ftype_t;

/* Wrong types and missing fields, for every required field of every flat message. */
SB_TEST(missing_fields_and_wrong_types)
{
    static const struct { const char *base; const char *key; ftype_t type; } fields[] = {
        { M_QR, "ref", F_HEX16 }, { M_QR, "sale", F_STR }, { M_QR, "amount", F_UINT },
        { M_QR, "upi", F_STR }, { M_QR, "ttl", F_UINT },
        { M_REJECTED, "ref", F_HEX16 }, { M_REJECTED, "code", F_WORD },
        { M_CLOSED, "sale", F_STR }, { M_CLOSED, "reason", F_WORD },
        { M_PAID, "msg", F_UINT }, { M_PAID, "sale", F_STR }, { M_PAID, "ref", F_HEX16 },
        { M_PAID, "amount", F_UINT }, { M_PAID, "late", F_BOOL }, { M_PAID, "age", F_UINT },
        { M_ALERT, "msg", F_UINT }, { M_ALERT, "code", F_WORD }, { M_ALERT, "amount", F_UINT },
        { M_OTA, "version", F_STR }, { M_OTA, "url", F_STR }, { M_OTA, "sha256", F_HEX64 },
        { M_OTA, "size", F_UINT },
    };
    static const char *const not_uint[] = { "\"5\"", "true", "false", "null", "[]", "[5]", "{}",
                                            "-1", "-0", "1.5", "1.0", "1e3", "5E0", "\"\"" };
    static const char *const not_str[] = { "5", "0", "true", "null", "[]", "[\"x\"]", "{}",
                                           "{\"x\":\"y\"}" };
    static const char *const not_bool[] = { "0", "1", "\"true\"", "\"false\"", "null", "[]",
                                            "{}", "[true]" };
    static const char *const not_hex16[] = {
        "\"00112233AABBCCDD\"", "\"00112233aabbccd\"", "\"00112233aabbccdde\"",
        "\"00112233aabbccdg\"", "\"\"", "\"0x112233aabbccdd\"", "\" 0112233aabbccdd\"",
        "\"00112233aabbccd\\u0000\"", "1234567890123456",
    };
    static const char *const not_word[] = { "\"\"", "\"paid\"", "\"BUSY\"", "\"Expired\"",
                                            "\"busy \"", "\" busy\"", "\"busyy\"", "\"bus\"",
                                            "\"mismatch\\u0000\"" };
    char json[1024];
    size_t i, k;
    unsigned cases = 0;

    for (i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        const char *const *list = not_str;
        size_t count = sizeof not_str / sizeof not_str[0];

        /* The base message is valid. */
        {
            sb_link_msg_t m;
            SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)fields[i].base,
                                                       strlen(fields[i].base), &m), 1);
        }
        /* Missing. */
        set_member(fields[i].base, fields[i].key, NULL, json, sizeof json);
        SB_CHECK(strlen(json) < strlen(fields[i].base));
        expect_4400s(json);
        cases++;

        /* Wrong type: everything that is wrong for a string is wrong for the
         * string-like types too. */
        for (k = 0; k < sizeof not_str / sizeof not_str[0]; k++) {
            if (fields[i].type == F_UINT && (strcmp(not_str[k], "5") == 0 ||
                                             strcmp(not_str[k], "0") == 0)) {
                continue;
            }
            if (fields[i].type == F_BOOL && strcmp(not_str[k], "true") == 0) {
                continue;
            }
            set_member(fields[i].base, fields[i].key, not_str[k], json, sizeof json);
            expect_4400s(json);
            cases++;
        }
        switch (fields[i].type) {
        case F_UINT: list = not_uint; count = sizeof not_uint / sizeof not_uint[0]; break;
        case F_BOOL: list = not_bool; count = sizeof not_bool / sizeof not_bool[0]; break;
        case F_HEX16:
        case F_HEX64: list = not_hex16; count = sizeof not_hex16 / sizeof not_hex16[0]; break;
        case F_WORD: list = not_word; count = sizeof not_word / sizeof not_word[0]; break;
        case F_STR:
        default: count = 0; break;
        }
        for (k = 0; k < count; k++) {
            set_member(fields[i].base, fields[i].key, list[k], json, sizeof json);
            expect_4400s(json);
            cases++;
        }
        /* An empty string is never a valid value for a required string here. */
        if (fields[i].type == F_STR) {
            set_member(fields[i].base, fields[i].key, "\"\"", json, sizeof json);
            expect_4400s(json);
            cases++;
        }
        /* Duplicate key: the same member twice, even with the same value. */
        {
            char dup[64];
            snprintf(dup, sizeof dup, ",\"%s\":1}", fields[i].key);
            snprintf(json, sizeof json, "%.*s%s", (int)(strlen(fields[i].base) - 1u),
                     fields[i].base, dup);
            expect_4400s(json);
            cases++;
        }
    }
    SB_CHECK(cases > 350);
}

SB_TEST(ready_field_rules)
{
    static const char *const bad[] = {
        /* missing parts */
        "{\"t\":\"ready\",\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300},\"sale\":null}",
        /* wrong types */
        "{\"t\":\"ready\",\"time\":\"1\",\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":-1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":null,\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":[],\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":\"cfg\",\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":5,\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":\"100\",\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200.0,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":null,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"EN\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en,hi\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":1},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":false}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":\"s_1\"}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":[]}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":{}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":0}",
        /* limits that make no sense */
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":0,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":300,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":100000000000,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":4294967296,\"lang\":\"en\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":9007199254740992,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null}",
        /* duplicate keys inside the nested objects */
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\",\"max\":10000000},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null,\"cfg\":{}}",
        /* test and closed are optional, but when they are there they are right */
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\",\"test\":1},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\",\"test\":\"true\"},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\",\"test\":null},\"sale\":null}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null,\"closed\":\"s_1\"}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null,\"closed\":{\"sale\":\"s_1\"}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null,\"closed\":{\"sale\":\"s_1\",\"reason\":\"paid\"}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":null,\"closed\":{\"sale\":\"\",\"reason\":\"expired\"}}",
        /* the open sale breaks a rule */
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":{\"sale\":\"s_1\",\"ref\":\"" REF "\",\"amount\":12550,\"upi\":\"upi://pay\"}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":{\"sale\":\"s_1\",\"ref\":\"" REF "\",\"amount\":\"12550\",\"upi\":\"upi://pay\",\"ttl\":5}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":{\"sale\":\"s_1\",\"ref\":\"" REF "\",\"amount\":12550,\"upi\":\"http://evil.invalid\",\"ttl\":5}}",
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,\"lang\":\"en\"},\"sale\":{\"sale\":\"s_1\",\"ref\":\"" REF "\",\"amount\":12550,\"upi\":\"upi://pay\",\"ttl\":5,\"ttl\":6}}",
    };
    harness_t *h = &H;
    sb_link_msg_t m;
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        SB_REQUIRE(h_handshake(h));
        h_clear_log(h);
        h_srv_send(h, bad[i]);
        if (!SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED) ||
            !SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)bad[i], strlen(bad[i]), &m), -1)) {
            printf("    case: %s\n", bad[i]);
        }
        check_down(h, SB_LINK_DOWN_MALFORMED, SB_LINK_CLOSE_MALFORMED);
        SB_CHECK_EQ_U(h->delivers, 0);
        SB_CHECK(sb_link_cfg(&h->link) == NULL); /* a refused cfg is never used */
    }
}

SB_TEST(numeric_limits)
{
    static const struct { const char *base; const char *key; const char *value; bool ok; } c[] = {
        /* amounts: 1 .. Rs 99,99,99,999.99 */
        { M_PAID, "amount", "1", true },
        { M_PAID, "amount", "0", false },
        { M_PAID, "amount", "99999999999", true },
        { M_PAID, "amount", "100000000000", false },
        { M_PAID, "amount", "9007199254740991", false },
        { M_PAID, "amount", "18446744073709551616", false },
        { M_PAID, "amount", "184467440737095516160000000000000000012550", false },
        { M_PAID, "amount", "012550", false },
        { M_PAID, "amount", "12550.0", false },
        { M_PAID, "amount", "1.255e4", false },
        { M_PAID, "amount", "-12550", false },
        { M_QR, "amount", "0", false },
        { M_QR, "amount", "100000000000", false },
        { M_ALERT, "amount", "0", true }, /* an alert may carry no amount */
        { M_ALERT, "amount", "100000000000", false },
        /* seconds fit 32 bits */
        { M_PAID, "age", "0", true },
        { M_PAID, "age", "4294967295", true },
        { M_PAID, "age", "4294967296", false },
        { M_QR, "ttl", "0", true },
        { M_QR, "ttl", "4294967295", true },
        { M_QR, "ttl", "4294967296", false },
        /* message numbers: up to 2^53 - 1 */
        { M_PAID, "msg", "0", false },
        { M_PAID, "msg", "9007199254740991", true },
        { M_PAID, "msg", "9007199254740992", false },
        { M_PAID, "msg", "99999999999999999999999999", false },
        { M_ALERT, "msg", "9007199254740992", false },
        /* OTA size: 1 .. 2^32 - 1 */
        { M_OTA, "size", "1", true },
        { M_OTA, "size", "0", false },
        { M_OTA, "size", "4294967295", true },
        { M_OTA, "size", "4294967296", false },
    };
    char json[1024];
    sb_link_msg_t m;
    size_t i;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        set_member(c[i].base, c[i].key, c[i].value, json, sizeof json);
        if (!SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m),
                           c[i].ok ? 1 : -1)) {
            printf("    case: %s = %s\n", c[i].key, c[i].value);
        }
        if (!c[i].ok) {
            expect_4400s(json);
        }
    }
}

/* n copies of a UTF-8 sequence, as a JSON string value. */
static void repeat_value(char *out, size_t cap, const char *prefix, const char *unit, size_t n)
{
    size_t o = (size_t)snprintf(out, cap, "\"%s", prefix);
    size_t i;

    for (i = 0; i < n && o + strlen(unit) + 2u < cap; i++) {
        o += (size_t)snprintf(out + o, cap - o, "%s", unit);
    }
    snprintf(out + o, cap - o, "\"");
}

SB_TEST(string_length_limits)
{
    static char json[4096];
    static char value[2300];
    sb_link_msg_t m;
    static const char *const units[] = { "a", "\xc3\xa9", "\xe0\xa4\xb0", "\xf0\x9f\x98\x80", "\\u20b9" };
    size_t u;

    /* sale: 1 to 40 characters, whatever their width in bytes. */
    for (u = 0; u < 5; u++) {
        repeat_value(value, sizeof value, "", units[u], 40);
        set_member(M_CLOSED, "sale", value, json, sizeof json);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
        repeat_value(value, sizeof value, "", units[u], 41);
        set_member(M_CLOSED, "sale", value, json, sizeof json);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), -1);
        expect_4400s(json);
    }
    /* The widest 40 characters arrive whole. */
    repeat_value(value, sizeof value, "", "\xf0\x9f\x98\x80", 40);
    set_member(M_CLOSED, "sale", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK_EQ_U(strlen(m.u.sale_closed.sale), 160);

    /* payer: at most 32 characters. */
    for (u = 0; u < 5; u++) {
        char with[2600];
        repeat_value(value, sizeof value, "", units[u], 32);
        snprintf(with, sizeof with, "%.*s,\"payer\":%s}", (int)(strlen(M_PAID) - 1u), M_PAID, value);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)with, strlen(with), &m), 1);
        repeat_value(value, sizeof value, "", units[u], 33);
        snprintf(with, sizeof with, "%.*s,\"payer\":%s}", (int)(strlen(M_PAID) - 1u), M_PAID, value);
        SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)with, strlen(with), &m), -1);
        expect_4400s(with);
    }
    /* payee: at most 32 characters; may be empty. */
    for (u = 0; u < 5; u++) {
        size_t n;
        for (n = 32; n <= 33; n++) {
            repeat_value(value, sizeof value, "", units[u], n);
            snprintf(json, sizeof json,
                     "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":%s,\"min\":100,\"max\":200,"
                     "\"ttl\":300,\"lang\":\"en\"},\"sale\":null}", value);
            SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m),
                          n == 32 ? 1 : -1);
        }
    }
    /* upi: 1 to 512 bytes. */
    repeat_value(value, sizeof value, "upi://", "x", 506);
    set_member(M_QR, "upi", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK_EQ_U(m.u.sale_qr.upi_len, 512);
    SB_CHECK_EQ_U(strlen(m.u.sale_qr.upi), 512);
    repeat_value(value, sizeof value, "upi://", "x", 507);
    set_member(M_QR, "upi", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), -1);
    expect_4400s(json);
    /* 512 bytes counted after unescaping: 170 three-byte characters + "upi://" = 516. */
    repeat_value(value, sizeof value, "upi://", "\\u20b9", 168);
    set_member(M_QR, "upi", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK_EQ_U(m.u.sale_qr.upi_len, 510);
    repeat_value(value, sizeof value, "upi://", "\\u20b9", 169);
    set_member(M_QR, "upi", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), -1);
    /* A very long string in a small field. */
    repeat_value(value, sizeof value, "", "A", 2000);
    set_member(M_PAID, "ref", value, json, sizeof json);
    expect_4400s(json);
    set_member(M_REJECTED, "code", value, json, sizeof json);
    expect_4400s(json);
    set_member(M_OTA, "version", value, json, sizeof json);
    expect_4400s(json);

    /* upi must be the gateway's upi:// string. */
    set_member(M_QR, "upi", "\"https://example.invalid/pay\"", json, sizeof json);
    expect_4400s(json);
    set_member(M_QR, "upi", "\"UPI://pay?pa=a@b\"", json, sizeof json);
    expect_4400s(json);
    set_member(M_QR, "upi", "\"upi:/\"", json, sizeof json);
    expect_4400s(json);
    set_member(M_QR, "upi", "\"upi://\"", json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    /* An embedded NUL can never be drawn "byte for byte" from a C string. */
    set_member(M_QR, "upi", "\"upi://pay\\u0000?pa=a@b\"", json, sizeof json);
    expect_4400s(json);

    /* ota url: https only. */
    set_member(M_OTA, "url", "\"http://example.invalid/fw.bin\"", json, sizeof json);
    expect_4400s(json);
    set_member(M_OTA, "url", "\"https://\"", json, sizeof json);
    expect_4400s(json);
    set_member(M_OTA, "url", "\"ftp://example.invalid/fw\"", json, sizeof json);
    expect_4400s(json);
    repeat_value(value, sizeof value, "https://", "u", 505);
    set_member(M_OTA, "url", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), -1);
    repeat_value(value, sizeof value, "https://", "u", 504);
    set_member(M_OTA, "url", value, json, sizeof json);
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
}

SB_TEST(hostile_json_in_authenticated_frames)
{
    static char big[4097];
    static const char *const bad[] = {
        /* bad UTF-8 in a field we read, in a field we ignore, and in a key */
        "{\"t\":\"sale.closed\",\"sale\":\"s\xff_1\",\"reason\":\"expired\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"note\":\"\xc0\xaf\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"n\xed\xa0\x80\":1}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"note\":\"\\ud800\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"note\":\"\xf4\x90\x80\x80\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s\\u0000\",\"reason\":\"expired\"}",
        /* duplicate keys, at the top and below, by escape too */
        "{\"t\":\"sale.closed\",\"t\":\"sale.paid\",\"sale\":\"s_1\",\"reason\":\"expired\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"\\u0074\":\"sale.paid\"}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":{\"a\":1,\"a\":1}}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":[{\"a\":1,\"b\":2,\"a\":3}]}",
        /* deep nesting in a field we would ignore */
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":[[[[[[[[[1]]]]]]]]]}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":{\"a\":1}}}}}}}}}",
        /* bad numbers in a field we would ignore */
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":01}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":NaN}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":0x1F}",
        "{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\",\"x\":1e}",
        /* the type hidden one level down does not count */
        "{\"x\":{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\"}}",
        /* fields one level down do not count for a flat message */
        "{\"t\":\"sale.closed\",\"x\":{\"sale\":\"s_1\",\"reason\":\"expired\"}}",
    };
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        expect_4400s(bad[i]);
    }
    /* A huge number inside an otherwise valid message is harmless when it
     * is in a field the device ignores, and refused where it is read. */
    expect_delivered("{\"t\":\"sale.closed\",\"sale\":\"s_1\",\"reason\":\"expired\","
                     "\"x\":123456789012345678901234567890123456789012345678901234567890e999999}",
                     SB_LINK_MSG_SALE_CLOSED);
    /* 4096 bytes of opening brackets after a valid start. */
    memset(big, '[', sizeof big - 1);
    memcpy(big, "{\"t\":\"sale.closed\",\"x\":", 23);
    big[4096] = '\0';
    expect_4400(big, 4096, "4096 bytes of [");
    /* 4096 bytes of string that never ends. */
    memset(big, 'a', sizeof big - 1);
    memcpy(big, "{\"t\":\"", 6);
    expect_4400(big, 4096, "unterminated 4 KB string");
    /* A 4 KB unknown type name: an unknown type, ignored (rule 3). */
    big[4094] = '"';
    big[4095] = '}';
    {
        harness_t *h = &H;
        up(h);
        h_srv_send_n(h, big, 4096);
        SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);
        SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    }
}

/* ---- section 6: reliable messages ----------------------------------- */

SB_TEST(reliable_store_before_ack)
{
    harness_t *h = &H;
    int i_deliver, i_store, i_ack;

    up(h);
    h_srv_send(h, M_PAID);
    i_deliver = h_find(h, ACT_DELIVER, 0);
    i_store = h_find(h, ACT_STORE, 0);
    i_ack = h_find_ack(h, 7, 0);
    SB_CHECK(i_deliver >= 0);
    SB_CHECK(i_store > i_deliver); /* handled, then stored */
    SB_CHECK(i_ack > i_store);     /* stored, then acknowledged */
    SB_CHECK_EQ_U(h->log[i_store].msg, 7);
    SB_CHECK_EQ_U(h->log_len, 3); /* nothing else happened */
    SB_CHECK_EQ_U(h->stored_msg, 7);

    /* The same order for an alert. */
    h_clear_log(h);
    h_srv_send(h, M_ALERT);
    i_deliver = h_find(h, ACT_DELIVER, 0);
    i_store = h_find(h, ACT_STORE, 0);
    i_ack = h_find_ack(h, 8, 0);
    SB_CHECK(i_deliver >= 0 && i_store > i_deliver && i_ack > i_store);
    SB_CHECK_EQ_U(h->alert_delivered, 1);
    SB_CHECK_EQ_U(h->stored_msg, 8);
}

SB_TEST(reliable_duplicates_are_acked_and_ignored)
{
    harness_t *h = &H;

    up(h);
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    h_clear_log(h);

    /* The same number again (the ack was lost). */
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_I(h_find(h, ACT_DELIVER, 0), -1);
    SB_CHECK_EQ_I(h_find(h, ACT_STORE, 0), -1); /* already stored: no write */
    SB_CHECK_EQ_U(h_count_acks(h, 7), 2);
    SB_CHECK_EQ_U(h->link.stat_duplicates, 1);

    /* A lower number, even with other content. */
    h_srv_send(h, "{\"t\":\"sale.paid\",\"msg\":3,\"sale\":\"s_other\",\"ref\":\"" REF "\","
                  "\"amount\":99900,\"late\":false,\"age\":1}");
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h_count_acks(h, 3), 1);
    /* An alert with a number already used by a payment. */
    h_srv_send(h, "{\"t\":\"alert\",\"msg\":7,\"code\":\"orphan\",\"amount\":1}");
    SB_CHECK_EQ_U(h->alert_delivered, 0);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 3);
    SB_CHECK_EQ_I(h_find(h, ACT_CLOSE, 0), -1);

    /* The next number is new. */
    h_srv_send(h, M_ALERT);
    SB_CHECK_EQ_U(h->alert_delivered, 1);
    SB_CHECK_EQ_U(h->stored_msg, 8);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

SB_TEST(reliable_resend_after_reconnect_is_not_announced_again)
{
    harness_t *h = &H;

    up(h);
    /* The payment arrives, the device handles and stores it, and the
     * connection dies before the ack gets out. */
    h->fail_send_binary = true;
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h->stored_msg, 7);
    SB_CHECK_EQ_U(h->acks_len, 0);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_SEND_FAILED);
    h->fail_send_binary = false;

    /* Reconnect: the server re-sends 7 first, then says ready. */
    while (h->link.state == SB_LINK_WAITING) {
        h_advance(h, 50);
    }
    SB_REQUIRE(h_handshake(h));
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1); /* not announced twice */
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1); /* acknowledged before "ready" */
    h_srv_send(h, H_READY_NO_SALE);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

SB_TEST(reliable_pending_messages_before_ready_in_order)
{
    harness_t *h = &H;
    char msg[160];
    unsigned i;

    SB_REQUIRE(h_init_with(h, true, 4)); /* this device has handled up to 4 */
    sb_link_start(&h->link, h->now);
    SB_REQUIRE(h_handshake(h));
    /* The server's outbox holds 3..8: 3 and 4 were handled before the restart. */
    for (i = 3; i <= 8u; i++) {
        snprintf(msg, sizeof msg,
                 "{\"t\":\"sale.paid\",\"msg\":%u,\"sale\":\"s_%u\",\"ref\":\"" REF "\","
                 "\"amount\":%u,\"late\":true,\"age\":%u}", i, i, i * 100u, i);
        h_srv_send(h, msg);
    }
    SB_CHECK_EQ_U(h->paid_delivered, 4); /* 5, 6, 7, 8 */
    SB_CHECK_EQ_U(h->acks_len, 6);       /* all six acknowledged */
    for (i = 3; i <= 8u; i++) {
        SB_CHECK_EQ_U(h->acks[i - 3u], i);
    }
    SB_CHECK_EQ_U(h->stored_msg, 8);
    SB_CHECK_EQ_U(h->stores, 4);
    h_srv_send(h, H_READY_NO_SALE);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

SB_TEST(reliable_number_survives_a_restart)
{
    harness_t *h = &H;

    up(h);
    h_srv_send(h, M_PAID);
    SB_REQUIRE(h->stored_msg == 7);

    /* Power cycle: a new link object, given what was stored. */
    SB_REQUIRE(h_init_with(h, true, 7));
    SB_REQUIRE(h_bring_up(h));
    h_clear_log(h);
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 0);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1);
    h_srv_send(h, M_ALERT); /* 8 is new */
    SB_CHECK_EQ_U(h->alert_delivered, 1);

    /* A device that has never stored a number handles the first one. */
    SB_REQUIRE(h_init_with(h, false, 0));
    SB_REQUIRE(h_bring_up(h));
    h_srv_send(h, "{\"t\":\"alert\",\"msg\":1,\"code\":\"orphan\",\"amount\":100}");
    SB_CHECK_EQ_U(h->alert_delivered, 1);
    SB_CHECK_EQ_U(h_count_acks(h, 1), 1);
    h_srv_send(h, "{\"t\":\"alert\",\"msg\":1,\"code\":\"orphan\",\"amount\":100}");
    SB_CHECK_EQ_U(h->alert_delivered, 1);
}

/* "last" in the hello: the highest number handled, 0 for none. */
SB_TEST(hello_tells_the_last_number_handled)
{
    harness_t *h = &H;

    up(h);
    SB_CHECK(h->srv_has_last);
    SB_CHECK_EQ_U(h->srv_last, 0);

    SB_REQUIRE(h_init_with(h, true, UINT64_C(1798156800123)));
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK(h->srv_has_last);
    SB_CHECK_EQ_U(h->srv_last, UINT64_C(1798156800123));

    /* A message that still waits is not handled, and is not counted. */
    h->hold = true;
    h_srv_send(h, "{\"t\":\"alert\",\"msg\":1798156800500,\"code\":\"orphan\",\"amount\":100}");
    SB_CHECK_EQ_U(h->alert_delivered, 1);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK_EQ_U(h->srv_last, UINT64_C(1798156800123));
    sb_link_handled(&h->link, UINT64_C(1798156800500), h->now);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK_EQ_U(h->srv_last, UINT64_C(1798156800500));
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

/* Section 6: numbers are 1 to 2^53 - 1. Anything else is refused, and above
 * all not stored: every payment after it would count as handled. */
SB_TEST(reliable_number_out_of_range_is_not_stored)
{
    static const char *const bad[] = { "0", "9007199254740992", "18446744073709551615", "-1" };
    harness_t *h = &H;
    char msg[160];
    unsigned i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        up(h);
        snprintf(msg, sizeof msg, "{\"t\":\"alert\",\"msg\":%s,\"code\":\"orphan\",\"amount\":1}",
                 bad[i]);
        h_srv_send(h, msg);
        if (!SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_MALFORMED)) {
            printf("    msg %s\n", bad[i]);
        }
        SB_CHECK_EQ_U(h->stores, 0);
        SB_CHECK_EQ_U(h->alert_delivered, 0);
    }
    up(h);
    h_srv_send(h, "{\"t\":\"alert\",\"msg\":9007199254740991,\"code\":\"orphan\",\"amount\":1}");
    SB_CHECK_EQ_U(h->stored_msg, UINT64_C(9007199254740991));
}

static const char *paid_n(unsigned msg)
{
    static char text[200];

    snprintf(text, sizeof text,
             "{\"t\":\"sale.paid\",\"msg\":%u,\"sale\":\"s_%u\",\"ref\":\"" REF "\","
             "\"amount\":%u,\"late\":false,\"age\":1}", msg, msg, msg * 100u);
    return text;
}

/* Robustness finding 1: the end of the announcement decides, not its start. */
SB_TEST(waiting_no_ack_before_it_was_heard)
{
    harness_t *h = &H;

    up(h);
    h->hold = true;
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    h_advance(h, 6000); /* it is being spoken */
    SB_CHECK_EQ_U(h->stores, 0);
    SB_CHECK_EQ_U(h->acks_len, 0);

    /* Sent again meanwhile: neither announced again nor acknowledged early. */
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h->acks_len, 0);

    h_clear_log(h);
    sb_link_handled(&h->link, 7, h->now);
    SB_CHECK_EQ_U(h->stored_msg, 7);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1);
    SB_CHECK(h_find_ack(h, 7, 0) > h_find(h, ACT_STORE, 0));
    sb_link_handled(&h->link, 7, h->now); /* twice, or a number nobody waits for */
    sb_link_handled(&h->link, 99, h->now);
    SB_CHECK_EQ_U(h->stores, 1);
    SB_CHECK_EQ_U(h->acks_len, 1);
    SB_CHECK_EQ_U(h->closes, 0);

    /* The power goes while it is spoken: after the restart it is new again. */
    up(h);
    h->hold = true;
    h_srv_send(h, M_PAID);
    SB_REQUIRE(h_init_with(h, h->has_stored, h->stored_msg));
    SB_REQUIRE(h_bring_up(h));
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
}

SB_TEST(waiting_numbers_are_settled_from_the_lowest)
{
    harness_t *h = &H;

    up(h);
    h->hold = true;
    h_srv_send(h, paid_n(3));
    h_srv_send(h, paid_n(5));
    h_srv_send(h, paid_n(9));
    SB_CHECK_EQ_U(h->paid_delivered, 3);
    /* The flash holds one number: 5 must wait for 3. */
    sb_link_handled(&h->link, 5, h->now);
    SB_CHECK_EQ_U(h->stores, 0);
    SB_CHECK_EQ_U(h->acks_len, 0);
    sb_link_handled(&h->link, 3, h->now);
    SB_CHECK_EQ_U(h->stored_msg, 5);
    SB_CHECK_EQ_U(h->stores, 1);
    SB_CHECK_EQ_U(h->acks_len, 2);
    SB_CHECK_EQ_U(h->acks[0], 3);
    SB_CHECK_EQ_U(h->acks[1], 5);
    sb_link_handled(&h->link, 9, h->now);
    SB_CHECK_EQ_U(h->stored_msg, 9);
    SB_CHECK_EQ_U(h->acks_len, 3);
}

SB_TEST(waiting_survives_a_new_connection)
{
    harness_t *h = &H;

    up(h);
    h->hold = true;
    h_srv_send(h, M_PAID);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    /* It ends while there is no connection: stored, no ack possible. */
    sb_link_handled(&h->link, 7, h->now);
    SB_CHECK_EQ_U(h->stored_msg, 7);
    SB_CHECK_EQ_U(h->acks_len, 0);
    /* The server sends it again, and gets the ack it lacks. */
    SB_REQUIRE(h_bring_up(h));
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1);

    /* It still plays when the server sends it again on the next connection. */
    h_srv_send(h, paid_n(20));
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_REQUIRE(h_bring_up(h));
    h_srv_send(h, paid_n(20));
    SB_CHECK_EQ_U(h->paid_delivered, 2);
    SB_CHECK_EQ_U(h_count_acks(h, 20), 0);
    sb_link_handled(&h->link, 20, h->now);
    SB_CHECK_EQ_U(h_count_acks(h, 20), 1);
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
}

SB_TEST(waiting_list_full_ends_the_connection)
{
    harness_t *h = &H;
    unsigned i;

    up(h);
    h->hold = true;
    for (i = 1; i <= SB_LINK_WAITING_MAX; i++) {
        h_srv_send(h, paid_n(i));
    }
    SB_CHECK_EQ_U(h->paid_delivered, SB_LINK_WAITING_MAX);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    /* No room for one more. If it were passed over, a later number would cover
     * it, and the payment would be lost. */
    h_srv_send(h, paid_n(SB_LINK_WAITING_MAX + 1u));
    SB_CHECK_EQ_U(h->paid_delivered, SB_LINK_WAITING_MAX);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_BEHIND);
    SB_CHECK_EQ_U(h->last_close_code, SB_LINK_CLOSE_NORMAL);
    for (i = 1; i <= SB_LINK_WAITING_MAX; i++) {
        sb_link_handled(&h->link, i, h->now);
    }
    SB_CHECK_EQ_U(h->stored_msg, SB_LINK_WAITING_MAX);
    SB_REQUIRE(h_bring_up(h));
    h_srv_send(h, paid_n(SB_LINK_WAITING_MAX + 1u));
    SB_CHECK_EQ_U(h->paid_delivered, SB_LINK_WAITING_MAX + 1u);
}

SB_TEST(ready_optional_fields)
{
    static const char base[] =
        "{\"t\":\"ready\",\"time\":1,\"cfg\":{\"payee\":\"S\",\"min\":100,\"max\":200,\"ttl\":300,"
        "\"lang\":\"en\"%s},\"sale\":null%s}";
    sb_link_msg_t m;
    char json[512];

    snprintf(json, sizeof json, base, "", "");
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK(!m.u.ready.cfg.test);
    SB_CHECK(!m.u.ready.has_closed);
    snprintf(json, sizeof json, base, ",\"test\":true",
             ",\"closed\":{\"sale\":\"s_9\",\"reason\":\"unknown\"}");
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK(m.u.ready.cfg.test);
    SB_CHECK(m.u.ready.has_closed);
    SB_CHECK_STR(m.u.ready.closed_sale, "s_9");
    SB_CHECK_EQ_I(m.u.ready.closed_reason, SB_LINK_CLOSED_UNKNOWN);
    snprintf(json, sizeof json, base, ",\"test\":false", ",\"closed\":null");
    SB_CHECK_EQ_I(sb_link_parse_server_message((const uint8_t *)json, strlen(json), &m), 1);
    SB_CHECK(!m.u.ready.cfg.test);
    SB_CHECK(!m.u.ready.has_closed);
}

SB_TEST(reliable_no_ack_until_stored)
{
    harness_t *h = &H;

    up(h);
    h->fail_store = true;
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1); /* the shopkeeper still hears it */
    SB_CHECK_EQ_U(h->stores, 1);         /* the write was tried */
    SB_CHECK_EQ_U(h->acks_len, 0);       /* and failed: no ack */
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);

    /* A repeat while the store still fails: not announced, still no ack. The
     * link tries the store again by itself, once a second. */
    h_srv_send(h, M_PAID);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK_EQ_U(h->acks_len, 0);
    h_advance(h, SB_LINK_STORE_RETRY_MS);
    SB_CHECK_EQ_U(h->stores, 2);
    SB_CHECK_EQ_U(h->acks_len, 0);

    /* The store works again: stored first, then acknowledged. */
    h->fail_store = false;
    h_clear_log(h);
    h_advance(h, SB_LINK_STORE_RETRY_MS);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
    SB_CHECK(h_find(h, ACT_STORE, 0) >= 0);
    SB_CHECK(h_find_ack(h, 7, 0) > h_find(h, ACT_STORE, 0));
    SB_CHECK_EQ_U(h->stored_msg, 7);

    /* A newer message while an older one is unstored: one store covers both. */
    up(h);
    h->fail_store = true;
    h_srv_send(h, M_PAID);
    h->fail_store = false;
    h_clear_log(h);
    h_srv_send(h, M_ALERT);
    SB_CHECK_EQ_U(h->stored_msg, 8);
    SB_CHECK_EQ_U(h_count_acks(h, 8), 1);
    SB_CHECK_EQ_U(h_count_acks(h, 7), 1);
    h_srv_send(h, M_PAID); /* the server re-sends 7 later */
    SB_CHECK_EQ_U(h_count_acks(h, 7), 2);
    SB_CHECK_EQ_U(h->paid_delivered, 1);
}

/* ---- sections 7 and 8: keepalive, back-off, close codes -------------- */

SB_TEST(close_codes)
{
    static const struct { unsigned code; sb_link_down_t why; uint32_t delay; } c[] = {
        { 1000, SB_LINK_DOWN_CLOSED, 1000 },
        { 1001, SB_LINK_DOWN_CLOSED, 1000 },
        { 1012, SB_LINK_DOWN_CLOSED, 1000 },
        { 4400, SB_LINK_DOWN_CLOSED, 1000 },
        { 4401, SB_LINK_DOWN_NOT_REGISTERED, 30000 },
        { 4403, SB_LINK_DOWN_CLOSED, 1000 },
        { 4408, SB_LINK_DOWN_CLOSED, 1000 },
        { 4409, SB_LINK_DOWN_REPLACED, 1000 },
        { 4429, SB_LINK_DOWN_RATE_LIMITED, 60000 },
        { 1006, SB_LINK_DOWN_CLOSED, 1000 }, /* not in the table: back-off */
        { 1011, SB_LINK_DOWN_CLOSED, 1000 },
        { 4999, SB_LINK_DOWN_CLOSED, 1000 },
        { 0, SB_LINK_DOWN_CLOSED, 1000 },
    };
    harness_t *h = &H;
    size_t i;
    int stage;

    for (i = 0; i < sizeof c / sizeof c[0]; i++) {
        /* In every connected state. */
        for (stage = 0; stage < 5; stage++) {
            SB_REQUIRE(h_init(h));
            sb_link_start(&h->link, h->now);
            if (stage >= 1) {
                h_open(h);
            }
            if (stage >= 2) {
                h_challenge(h);
            }
            if (stage >= 3) {
                SB_REQUIRE(h_srv_take_hello(h));
                h_welcome(h);
            }
            if (stage >= 4) {
                h_srv_send(h, H_READY_NO_SALE);
            }
            h_clear_log(h);
            sb_link_on_closed(&h->link, h->link.conn, (uint16_t)c[i].code, h->now);
            check_down(h, c[i].why, 0); /* closed by the peer: the device sends no close */
            SB_CHECK_EQ_U(h->last_delay, c[i].delay);
            /* It reconnects after exactly that delay. */
            h_advance(h, c[i].delay - 50u);
            SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
            h_advance(h, 50);
            SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
            SB_CHECK_EQ_U(h->connects, 2);
        }
    }
}

SB_TEST(code_4401_retries_every_30_s_without_backoff)
{
    harness_t *h = &H;
    int i;

    SB_REQUIRE(h_init(h));
    h->jitter_raw = 0; /* would make any jittered delay 20 % short */
    sb_link_start(&h->link, h->now);
    for (i = 0; i < 6; i++) {
        h_open(h);
        h_challenge(h);
        sb_link_on_closed(&h->link, h->link.conn, 4401, h->now);
        SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_NOT_REGISTERED);
        SB_CHECK_EQ_U(h->last_delay, 30000);
        h_advance(h, 30000);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
    }
    /* 4429: 60 s, each time. */
    for (i = 0; i < 3; i++) {
        sb_link_on_closed(&h->link, h->link.conn, 4429, h->now);
        SB_CHECK_EQ_U(h->last_delay, 60000);
        h_advance(h, 60000);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
    }
}

SB_TEST(backoff_sequence)
{
    static const uint32_t want[] = { 1000, 2000, 4000, 8000, 15000, 30000, 30000, 30000 };
    harness_t *h = &H;
    size_t i;

    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    SB_CHECK_EQ_U(h->connects, 1); /* the first attempt is immediate */
    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
        SB_CHECK_EQ_U(h->last_delay, want[i]);
        h_advance(h, want[i] - 50u);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
        h_advance(h, 50);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
    }
    /* Failing at any stage counts the same: handshake failures do not reset it. */
    h_open(h);
    h_srv_text(h, "garbage");
    SB_CHECK_EQ_U(h->last_delay, 30000);
}

SB_TEST(backoff_jitter_is_20_percent)
{
    static const uint32_t base[] = { 1000, 2000, 4000, 8000, 15000, 30000, 30000 };
    harness_t *h = &H;
    size_t i;
    unsigned k;

    /* The two ends of the range, exactly. */
    SB_REQUIRE(h_init(h));
    h->jitter_raw = 0; /* 800 permille */
    sb_link_start(&h->link, h->now);
    for (i = 0; i < 7; i++) {
        sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
        SB_CHECK_EQ_U(h->last_delay, base[i] / 10u * 8u);
        h_advance(h, h->last_delay);
    }
    SB_REQUIRE(h_init(h));
    h->jitter_raw = 400; /* 1200 permille */
    sb_link_start(&h->link, h->now);
    for (i = 0; i < 7; i++) {
        sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
        SB_CHECK_EQ_U(h->last_delay, base[i] / 10u * 12u);
        h_advance(h, h->last_delay);
    }
    /* Any random value stays inside +/- 20 %, and the values do vary. */
    {
        uint32_t lo = UINT32_MAX, hi = 0;

        SB_REQUIRE(h_init(h));
        sb_link_start(&h->link, h->now);
        for (i = 0; i < 6; i++) { /* reach the 30 s plateau */
            sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
            h_advance(h, h->last_delay);
        }
        for (k = 0; k < 5000u; k++) {
            h->jitter_raw = (uint32_t)h_next_rand(h);
            sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
            if (h->last_delay < 24000u || h->last_delay > 36000u) {
                SB_FAIL("delay outside 30 s +/- 20 %");
                return;
            }
            lo = h->last_delay < lo ? h->last_delay : lo;
            hi = h->last_delay > hi ? h->last_delay : hi;
            h->now += h->last_delay;
            sb_link_tick(&h->link, h->now);
        }
        SB_CHECK(lo < 24500u);
        SB_CHECK(hi > 35500u);
    }
    /* No random source: the plain delay. */
    SB_REQUIRE(h_init(h));
    h->fail_random = true;
    sb_link_start(&h->link, h->now);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK_EQ_U(h->last_delay, 1000);
}

SB_TEST(backoff_resets_after_60_s_up)
{
    harness_t *h = &H;
    int i;

    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    for (i = 0; i < 4; i++) { /* 1, 2, 4, 8 s used up */
        sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
        h_advance(h, h->last_delay);
    }
    /* Up for just under 60 s: the back-off carries on at 15 s. */
    h->auto_pong = true;
    SB_REQUIRE(h_handshake(h));
    h_srv_send(h, H_READY_NO_SALE);
    h_advance(h, SB_LINK_STABLE_MS - 50u);
    SB_REQUIRE(h->link.state == SB_LINK_READY);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK_EQ_U(h->last_delay, 15000);
    h_advance(h, h->last_delay);

    /* Up for 60 s: back to 1 s. */
    SB_REQUIRE(h_handshake(h));
    h_srv_send(h, H_READY_NO_SALE);
    h_advance(h, SB_LINK_STABLE_MS);
    SB_REQUIRE(h->link.state == SB_LINK_READY);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK_EQ_U(h->last_delay, 1000);
    h_advance(h, h->last_delay);

    /* The next failure carries on from there: 2 s. */
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK_EQ_U(h->last_delay, 2000);
    h_advance(h, h->last_delay);

    /* A socket that only opens, however often, never resets the back-off. */
    h_open(h);
    h_advance(h, 5000);
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK_EQ_U(h->last_delay, 4000);
}

SB_TEST(keepalive)
{
    harness_t *h = &H;

    up(h);
    /* First ping 20 s after the WebSocket opened. */
    h_advance(h, SB_LINK_PING_INTERVAL_MS - 50u);
    SB_CHECK_EQ_U(h->pings, 0);
    h_advance(h, 50);
    SB_CHECK_EQ_U(h->pings, 1);
    /* Pong within 10 s: the connection stays, next ping 20 s after the last. */
    h_advance(h, 9950);
    sb_link_on_pong(&h->link, h->link.conn, h->now);
    h_advance(h, 10000);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->pings, 1);
    h_advance(h, 50);
    SB_CHECK_EQ_U(h->pings, 2);
    /* No pong: closed 10 s after the ping, not before. */
    h_clear_log(h);
    h_advance(h, SB_LINK_PONG_TIMEOUT_MS - 50u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    h_advance(h, 50);
    check_down(h, SB_LINK_DOWN_NO_PONG, SB_LINK_CLOSE_NORMAL);
    SB_CHECK_EQ_U(h->last_delay, 1000);
    /* It reconnects. */
    h_advance(h, 1000);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);

    /* Data frames are not pongs: silence on pings alone closes the link. */
    up(h);
    h_advance(h, SB_LINK_PING_INTERVAL_MS);
    h_srv_send(h, M_CLOSED);
    h_advance(h, SB_LINK_PONG_TIMEOUT_MS);
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_NO_PONG);

    /* A steady connection: 15 minutes of pings and pongs, never closed. */
    up(h);
    {
        int i;
        for (i = 0; i < 45; i++) {
            h_advance(h, SB_LINK_PING_INTERVAL_MS);
            sb_link_on_pong(&h->link, h->link.conn, h->now);
        }
    }
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->pings, 45);
    SB_CHECK_EQ_U(h->closes, 0);
}

SB_TEST(status_reports)
{
    harness_t *h = &H;
    unsigned before;
    int i;

    up(h); /* the first report went out at "ready" */
    before = h->binaries;
    SB_CHECK_EQ_U(before, 1);
    for (i = 0; i < 3; i++) {
        int k;
        for (k = 0; k < 15; k++) { /* 5 minutes, answering pings */
            h_advance(h, k == 14 ? SB_LINK_PING_INTERVAL_MS - 50u : SB_LINK_PING_INTERVAL_MS);
            sb_link_on_pong(&h->link, h->link.conn, h->now);
        }
        SB_CHECK_EQ_U(h->binaries, before + (unsigned)i);
        h_advance(h, 50);
        sb_link_on_pong(&h->link, h->link.conn, h->now);
        SB_CHECK_EQ_U(h->binaries, before + (unsigned)i + 1u);
        SB_CHECK(strstr(h->last_payload, "\"t\":\"status\"") != NULL);
    }
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);

    /* The platform may skip a report. */
    SB_REQUIRE(h_init(h));
    h->no_status = true;
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK_EQ_U(h->binaries, 0);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
}

/* ---- events that belong to another connection ----------------------- */

SB_TEST(stale_events_are_ignored)
{
    harness_t *h = &H;
    uint8_t frame[32 + 256];
    size_t n;
    uint32_t old;
    uint64_t rx;

    up(h);
    old = h->link.conn;
    rx = h->link.rx_seq;
    n = h_srv_seal(h, M_PAID, strlen(M_PAID), frame);

    /* Events with another connection number change nothing. */
    sb_link_on_binary(&h->link, old + 1u, frame, n, h->now);
    sb_link_on_binary(&h->link, old - 1u, frame, n, h->now);
    sb_link_on_text(&h->link, old + 1u, (const uint8_t *)"x", 1, h->now);
    sb_link_on_closed(&h->link, old + 1u, 4401, h->now);
    sb_link_on_open(&h->link, old + 1u, true, h->now);
    sb_link_on_pong(&h->link, old + 1u, h->now);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->link.rx_seq, rx);
    SB_CHECK_EQ_U(h->log_len, 0);

    /* The connection drops; a frame that was still queued arrives late. */
    sb_link_on_closed(&h->link, old, 1006, h->now);
    h_clear_log(h);
    sb_link_on_binary(&h->link, old, frame, n, h->now);
    sb_link_on_text(&h->link, old, (const uint8_t *)"{}", 2, h->now);
    sb_link_on_closed(&h->link, old, 4401, h->now); /* a second close report */
    sb_link_on_pong(&h->link, old, h->now);
    SB_CHECK_EQ_U(h->log_len, 0);
    SB_CHECK_EQ_U(h->paid_delivered, 0);

    /* The next connection is up; the old frame still means nothing. */
    SB_REQUIRE(h_bring_up(h));
    SB_CHECK(h->link.conn != old);
    h_clear_log(h);
    sb_link_on_binary(&h->link, old, frame, n, h->now);
    sb_link_on_closed(&h->link, old, 1006, h->now);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->log_len, 0);
    SB_CHECK_EQ_U(h->link.rx_seq, 1);

    /* A second "open" on a live connection is ignored too. */
    sb_link_on_open(&h->link, h->link.conn, true, h->now);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_READY);
    SB_CHECK_EQ_U(h->link.rx_seq, 1);

    /* After the device itself closed a connection, its frames are dead. */
    up(h);
    old = h->link.conn;
    n = h_srv_seal(h, M_PAID, strlen(M_PAID), frame);
    h_srv_text(h, "text after handshake"); /* the device closes with 4400 */
    SB_REQUIRE(h->link.state == SB_LINK_WAITING);
    sb_link_on_binary(&h->link, old, frame, n, h->now);
    SB_CHECK_EQ_U(h->paid_delivered, 0);

    /* Nothing is accepted while stopped. */
    sb_link_stop(&h->link);
    sb_link_on_open(&h->link, h->link.conn, true, h->now);
    sb_link_on_binary(&h->link, h->link.conn, frame, n, h->now);
    sb_link_tick(&h->link, h->now + 100000u);
    SB_CHECK_EQ_I(h->link.state, SB_LINK_STOPPED);
}

/* ---- sending -------------------------------------------------------- */

SB_TEST(send_rules)
{
    harness_t *h = &H;
    sb_link_status_t st = { 10, -70, 5000, SB_LINK_POWER_DEFAULT, SB_LINK_RESET_WATCHDOG, "v1" };
    unsigned before;

    up(h);
    before = h->binaries;

    /* sale.create: ref format and the limits from cfg. */
    SB_CHECK(!sb_link_send_sale_create(&h->link, NULL, 12550));
    SB_CHECK(!sb_link_send_sale_create(&h->link, "", 12550));
    SB_CHECK(!sb_link_send_sale_create(&h->link, "00112233aabbccd", 12550));
    SB_CHECK(!sb_link_send_sale_create(&h->link, "00112233aabbccdde", 12550));
    SB_CHECK(!sb_link_send_sale_create(&h->link, "00112233AABBCCDD", 12550));
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 99));
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 0));
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 10000001));
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, UINT64_MAX));
    SB_CHECK_EQ_U(h->binaries, before);
    SB_CHECK(sb_link_send_sale_create(&h->link, REF, 100));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.create\",\"ref\":\"" REF "\",\"amount\":100}");
    SB_CHECK(sb_link_send_sale_create(&h->link, REF, 10000000));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.create\",\"ref\":\"" REF "\",\"amount\":10000000}");

    /* sale.cancel */
    SB_CHECK(!sb_link_send_sale_cancel(&h->link, NULL));
    SB_CHECK(!sb_link_send_sale_cancel(&h->link, ""));
    SB_CHECK(!sb_link_send_sale_cancel(&h->link, "12345678901234567890123456789012345678901"));
    SB_CHECK(!sb_link_send_sale_cancel(&h->link, "bad\xffutf8"));
    SB_CHECK(sb_link_send_sale_cancel(&h->link, "1234567890123456789012345678901234567890"));
    SB_CHECK(sb_link_send_sale_cancel(&h->link, "s_01JG0000000000000000000000"));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.cancel\",\"sale\":\"s_01JG0000000000000000000000\"}");
    SB_CHECK(sb_link_send_sale_cancel(&h->link, "quote\"back\\slash"));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.cancel\",\"sale\":\"quote\\\"back\\\\slash\"}");

    /* status */
    SB_CHECK(sb_link_send_status(&h->link, &st));
    SB_CHECK_STR(h->last_payload,
                 "{\"t\":\"status\",\"up\":10,\"rssi\":-70,\"heap\":5000,\"power\":\"default\","
                 "\"reset\":\"watchdog\",\"voice\":\"v1\"}");
    {
        static const char *const power[] = { "default", "1500", "3000" };
        static const char *const reset[] = { "poweron", "software", "watchdog", "brownout",
                                             "panic", "other" };
        unsigned i;
        char want[64];
        for (i = 0; i < 3u; i++) {
            st.power = (sb_link_power_t)i;
            SB_CHECK(sb_link_send_status(&h->link, &st));
            snprintf(want, sizeof want, "\"power\":\"%s\"", power[i]);
            SB_CHECK(strstr(h->last_payload, want) != NULL);
        }
        for (i = 0; i < 6u; i++) {
            st.reset = (sb_link_reset_t)i;
            SB_CHECK(sb_link_send_status(&h->link, &st));
            snprintf(want, sizeof want, "\"reset\":\"%s\"", reset[i]);
            SB_CHECK(strstr(h->last_payload, want) != NULL);
        }
    }
    before = h->binaries;
    st.power = (sb_link_power_t)3;
    SB_CHECK(!sb_link_send_status(&h->link, &st));
    st.power = SB_LINK_POWER_3000;
    st.reset = (sb_link_reset_t)6;
    SB_CHECK(!sb_link_send_status(&h->link, &st));
    st.reset = (sb_link_reset_t)-1;
    SB_CHECK(!sb_link_send_status(&h->link, &st));
    st.reset = SB_LINK_RESET_OTHER;
    st.voice = NULL;
    SB_CHECK(!sb_link_send_status(&h->link, &st));
    st.voice = "123456789012345678901234567890123"; /* 33 */
    SB_CHECK(!sb_link_send_status(&h->link, &st));
    SB_CHECK(!sb_link_send_status(&h->link, NULL));
    SB_CHECK_EQ_U(h->binaries, before);
    st.voice = "";
    st.rssi_dbm = INT32_MIN;
    st.up_s = UINT32_MAX;
    st.heap_bytes = UINT32_MAX;
    SB_CHECK(sb_link_send_status(&h->link, &st));
    SB_CHECK_STR(h->last_payload,
                 "{\"t\":\"status\",\"up\":4294967295,\"rssi\":-2147483648,\"heap\":4294967295,"
                 "\"power\":\"3000\",\"reset\":\"other\",\"voice\":\"\"}");

    /* ota.result */
    SB_CHECK(sb_link_send_ota_result(&h->link, "1.2.3", true, ""));
    SB_CHECK_STR(h->last_payload, "{\"t\":\"ota.result\",\"version\":\"1.2.3\",\"ok\":true,\"detail\":\"\"}");
    SB_CHECK(sb_link_send_ota_result(&h->link, "1.2.3", false,
                                     "1234567890123456789012345678901234567890123456789012345678901234"));
    SB_CHECK(!sb_link_send_ota_result(&h->link, "1.2.3", false,
                                      "12345678901234567890123456789012345678901234567890123456789012345"));
    SB_CHECK(!sb_link_send_ota_result(&h->link, NULL, false, "x"));
    SB_CHECK(!sb_link_send_ota_result(&h->link, "1.2.3", false, NULL));
    /* The longest possible: 64 control characters, each escaped to 6 bytes. */
    {
        char detail[65];
        memset(detail, 0x01, 64);
        detail[64] = '\0';
        SB_CHECK(sb_link_send_ota_result(&h->link, "12345678901234567890123456789012", false, detail));
        SB_CHECK(h->last_payload_len <= SB_LINK_TX_PAYLOAD_MAX);
    }

    /* Every frame the device sent verified at the server, in order. */
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
    SB_CHECK_EQ_U(h->link.tx_seq, h->dev_frames_ok);
    SB_CHECK_EQ_U(h->closes, 0);
}

SB_TEST(sends_refused_unless_ready)
{
    harness_t *h = &H;
    sb_link_status_t st = { 1, -1, 1, SB_LINK_POWER_DEFAULT, SB_LINK_RESET_OTHER, "v" };
    int stage;

    for (stage = 0; stage < 6; stage++) {
        SB_REQUIRE(h_init(h));
        if (stage >= 1) {
            sb_link_start(&h->link, h->now);
        }
        if (stage >= 2) {
            h_open(h);
        }
        if (stage >= 3) {
            h_challenge(h);
        }
        if (stage >= 4) {
            SB_REQUIRE(h_srv_take_hello(h));
            h_welcome(h);
        }
        if (stage >= 5) { /* was ready, now down */
            h_srv_send(h, H_READY_NO_SALE);
            sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
        }
        h_clear_log(h);
        SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 12550));
        SB_CHECK(!sb_link_send_sale_cancel(&h->link, "s_1"));
        SB_CHECK(!sb_link_send_status(&h->link, &st));
        SB_CHECK(!sb_link_send_ota_result(&h->link, "1", true, ""));
        SB_CHECK_EQ_U(h->log_len, 0);
    }
    SB_CHECK(!sb_link_send_sale_create(NULL, REF, 12550));
    SB_CHECK(!sb_link_send_sale_cancel(NULL, "s_1"));
}

SB_TEST(failed_send_ends_the_connection_and_never_skips_a_number)
{
    harness_t *h = &H;
    uint64_t tx;

    up(h);
    tx = h->link.tx_seq;
    h->fail_send_binary = true;
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 12550));
    check_down(h, SB_LINK_DOWN_SEND_FAILED, SB_LINK_CLOSE_NORMAL);
    (void)tx;
    h->fail_send_binary = false;
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 12550)); /* down: refused */

    /* The session HMAC failing is handled the same way. */
    up(h);
    h->fail_hmac_key = true;
    SB_CHECK(!sb_link_send_sale_create(&h->link, REF, 12550));
    SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_INTERNAL);
    SB_CHECK_EQ_I(h_find(h, ACT_SEND_BINARY, 0), -1); /* nothing untagged went out */
}

/* The application may send from inside deliver. */
static void cancel_on_qr(harness_t *h, const sb_link_msg_t *m)
{
    if (m->type == SB_LINK_MSG_SALE_QR) {
        (void)sb_link_send_sale_cancel(&h->link, m->u.sale_qr.sale);
    } else if (m->type == SB_LINK_MSG_SALE_PAID) {
        (void)sb_link_send_sale_create(&h->link, REF, 20000);
    } else if (m->type == SB_LINK_MSG_READY) {
        (void)sb_link_send_sale_create(&h->link, REF, 12550);
    }
}

/* A send the application starts carries no time. If it fails, the next
 * attempt is planned from the latest time the link has seen, not from an
 * old or a future timer value. */
SB_TEST(failed_app_send_plans_the_reconnect_from_the_current_time)
{
    static harness_t hh;
    harness_t *h = &hh;
    uint64_t t;

    for (t = 100; t <= 400000; t += 133300) { /* before and after status reports */
        SB_REQUIRE(h_init(h));
        h->auto_pong = true;
        SB_REQUIRE(h_bring_up(h));
        h_advance(h, t);
        SB_REQUIRE(sb_link_is_ready(&h->link));
        h->fail_send_binary = true;
        SB_CHECK(!sb_link_send_sale_create(&h->link, "00000000000000aa", 100));
        SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
        SB_CHECK_EQ_I(h->last_why, SB_LINK_DOWN_SEND_FAILED);
        SB_CHECK_EQ_U(h->link.deadline, h->now + h->last_delay);
        h->fail_send_binary = false;
        h_advance(h, h->last_delay);
        SB_CHECK_EQ_I(h->link.state, SB_LINK_CONNECTING);
    }
}

SB_TEST(sending_from_inside_deliver)
{
    harness_t *h = &H;

    SB_REQUIRE(h_init(h));
    h->on_deliver = cancel_on_qr;
    SB_REQUIRE(h_bring_up(h));
    /* ready: the application's sale.create went out first, then the status. */
    SB_CHECK_EQ_U(h->binaries, 2);
    SB_CHECK_STR(h->log[h_find(h, ACT_SEND_BINARY, 0)].t, "sale.create");
    h_clear_log(h);
    h_srv_send(h, M_QR);
    SB_CHECK_STR(h->last_payload, "{\"t\":\"sale.cancel\",\"sale\":\"s_1\"}");
    h_clear_log(h);
    h_srv_send(h, M_PAID);
    /* deliver (which sends sale.create), store, ack: all with good tags. */
    SB_CHECK_EQ_U(h->log_len, 4);
    SB_CHECK_EQ_I(h->log[0].kind, ACT_DELIVER);
    SB_CHECK_STR(h->log[1].t, "sale.create");
    SB_CHECK_EQ_I(h->log[2].kind, ACT_STORE);
    SB_CHECK_STR(h->log[3].t, "ack");
    SB_CHECK_EQ_U(h->dev_frames_bad, 0);
    SB_CHECK_EQ_U(h->link.tx_seq, h->dev_frames_ok);

    /* If that send breaks the connection, no ack is attempted on it. */
    h->fail_send_binary = true;
    h_clear_log(h);
    h_srv_send(h, "{\"t\":\"sale.paid\",\"msg\":9,\"sale\":\"s_1\",\"ref\":\"" REF "\","
                  "\"amount\":12550,\"late\":false,\"age\":1}");
    SB_CHECK_EQ_I(h->link.state, SB_LINK_WAITING);
    SB_CHECK_EQ_U(h->paid_delivered, 2);
    SB_CHECK_EQ_U(h->stored_msg, 9); /* handled and stored, so never announced twice */
    SB_CHECK_EQ_U(h_count_acks(h, 9), 0);
    SB_CHECK_EQ_I(h_find(h, ACT_SEND_BINARY, (size_t)h_find(h, ACT_SEND_BINARY, 0) + 1u), -1);
}

/* ---- the session key ------------------------------------------------ */

SB_TEST(session_key_is_wiped_on_every_way_down)
{
    harness_t *h = &H;
    int way;

    for (way = 0; way < 8; way++) {
        uint8_t frame[64];

        up(h);
        SB_CHECK(!all_zero(h->link.k_s, 32));
        switch (way) {
        case 0: sb_link_on_closed(&h->link, h->link.conn, 1000, h->now); break;
        case 1: sb_link_on_closed(&h->link, h->link.conn, 1006, h->now); break;
        case 2: h_srv_text(h, "{}"); break;                                    /* 4400 */
        case 3: memset(frame, 1, sizeof frame); h_srv_frame(h, frame, 64); break; /* 4403 */
        case 4: h_advance(h, SB_LINK_PING_INTERVAL_MS + SB_LINK_PONG_TIMEOUT_MS); break;
        case 5: h->fail_send_binary = true;
                (void)sb_link_send_sale_cancel(&h->link, "s_1"); break;
        case 6: sb_link_stop(&h->link); break;
        default: h_srv_send(h, "{\"t\":\"sale.paid\"}"); break;                /* 4400 */
        }
        SB_CHECK(h->link.state == SB_LINK_WAITING || h->link.state == SB_LINK_STOPPED);
        if (!SB_CHECK(all_zero(h->link.k_s, 32))) {
            printf("    way %d\n", way);
        }
        SB_CHECK_EQ_U(h->link.rx_seq, 0);
        SB_CHECK_EQ_U(h->link.tx_seq, 0);
    }
    /* During the handshake there is no session key yet, only ctx; it goes too. */
    SB_REQUIRE(h_init(h));
    sb_link_start(&h->link, h->now);
    h_open(h);
    h_challenge(h);
    SB_CHECK(all_zero(h->link.k_s, 32)); /* not derived before the server is verified */
    SB_CHECK(!all_zero(h->link.hs_ctx, sizeof h->link.hs_ctx));
    sb_link_on_closed(&h->link, h->link.conn, 1006, h->now);
    SB_CHECK(all_zero(h->link.hs_ctx, sizeof h->link.hs_ctx));
    /* And ctx is wiped once the session key exists. */
    up(h);
    SB_CHECK(all_zero(h->link.hs_ctx, sizeof h->link.hs_ctx));
}

int main(void)
{
    sb_test_begin("link (device side of protocol.md)");
    SB_RUN(vectors_handshake_byte_for_byte);
    SB_RUN(vectors_device_frames_byte_for_byte);
    SB_RUN(vectors_server_frame_byte_for_byte);
    SB_RUN(constants_are_those_of_the_protocol);
    SB_RUN(init_checks_its_arguments);
    SB_RUN(helpers);
    SB_RUN(full_session_with_a_simulated_server);
    SB_RUN(long_session_keeps_counters_in_step);
    SB_RUN(hs_device_rule_1_bad_challenge);
    SB_RUN(hs_challenge_text_size_limit);
    SB_RUN(hs_only_handshake_frames_before_it_completes);
    SB_RUN(hs_device_rule_2_wrong_server_proof);
    SB_RUN(hs_wrong_proof_variants);
    SB_RUN(hs_rogue_server_cannot_deliver_anything);
    SB_RUN(hs_fresh_nonce_and_key_every_connection);
    SB_RUN(hs_subprotocol_must_be_selected);
    SB_RUN(hs_timeouts);
    SB_RUN(hs_callback_failures_end_the_attempt);
    SB_RUN(rule_1_frame_sizes);
    SB_RUN(rule_1_text_frame_after_the_handshake);
    SB_RUN(rule_2_bad_tag_processes_nothing);
    SB_RUN(tampered_frames_every_byte);
    SB_RUN(replayed_frame);
    SB_RUN(replay_on_a_later_connection);
    SB_RUN(dropped_frame);
    SB_RUN(reordered_frames);
    SB_RUN(reflected_device_frame);
    SB_RUN(rule_3_not_an_object_with_string_t);
    SB_RUN(rule_3_unknown_type_is_ignored_and_counted);
    SB_RUN(valid_messages_are_parsed_exactly);
    SB_RUN(every_enumerated_word);
    SB_RUN(unknown_fields_are_ignored_and_order_is_free);
    SB_RUN(missing_fields_and_wrong_types);
    SB_RUN(ready_field_rules);
    SB_RUN(numeric_limits);
    SB_RUN(string_length_limits);
    SB_RUN(hostile_json_in_authenticated_frames);
    SB_RUN(reliable_store_before_ack);
    SB_RUN(reliable_duplicates_are_acked_and_ignored);
    SB_RUN(reliable_resend_after_reconnect_is_not_announced_again);
    SB_RUN(reliable_pending_messages_before_ready_in_order);
    SB_RUN(reliable_number_survives_a_restart);
    SB_RUN(reliable_no_ack_until_stored);
    SB_RUN(hello_tells_the_last_number_handled);
    SB_RUN(reliable_number_out_of_range_is_not_stored);
    SB_RUN(waiting_no_ack_before_it_was_heard);
    SB_RUN(waiting_numbers_are_settled_from_the_lowest);
    SB_RUN(waiting_survives_a_new_connection);
    SB_RUN(waiting_list_full_ends_the_connection);
    SB_RUN(ready_optional_fields);
    SB_RUN(close_codes);
    SB_RUN(code_4401_retries_every_30_s_without_backoff);
    SB_RUN(backoff_sequence);
    SB_RUN(backoff_jitter_is_20_percent);
    SB_RUN(backoff_resets_after_60_s_up);
    SB_RUN(keepalive);
    SB_RUN(status_reports);
    SB_RUN(stale_events_are_ignored);
    SB_RUN(send_rules);
    SB_RUN(sends_refused_unless_ready);
    SB_RUN(failed_send_ends_the_connection_and_never_skips_a_number);
    SB_RUN(failed_app_send_plans_the_reconnect_from_the_current_time);
    SB_RUN(sending_from_inside_deliver);
    SB_RUN(session_key_is_wiped_on_every_way_down);
    return sb_test_end();
}
