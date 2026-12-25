/*
 * link_harness.h - a fake platform and a simulated server for sb_link tests.
 *
 * Header-only (static inline), used by test_link.c, test_sale_link.c and
 * test_fuzz.c.
 *
 * The fake platform implements sb_link_io_t and writes every action the
 * link takes into a log, in order. The simulated server holds its own copy
 * of K_dev and does its half of protocol.md with the test-only HMAC
 * (support/test_sha256.c), by a separate code path from the link: it builds
 * ctx from the "hello" it receives, checks the device proof, derives K_s
 * itself and checks the tag of every frame the device sends with its own
 * counter. So "the server accepted every device frame" proves that the two
 * sides agree on keys and counters.
 *
 * Callbacks never call back into sb_link_on_*: the test drives both sides
 * step by step, as a real event loop would.
 */
#ifndef LINK_HARNESS_H
#define LINK_HARNESS_H

#include <stdio.h>
#include <string.h>

#include "protocol_vectors.h"
#include "sb_json.h"
#include "sb_link.h"
#include "test_sha256.h"

#define H_LOG_MAX 256u
#define H_TX_MAX 1024u
#define H_ACKS_MAX 64u

typedef enum {
    ACT_CONNECT = 1,
    ACT_SEND_TEXT,
    ACT_SEND_BINARY,
    ACT_PING,
    ACT_CLOSE,
    ACT_RECONNECT,
    ACT_DELIVER,
    ACT_STORE,
    ACT_GET_STATUS
} h_act_kind_t;

typedef struct {
    h_act_kind_t kind;
    uint32_t conn;
    uint16_t code;         /* ACT_CLOSE */
    uint32_t delay;        /* ACT_RECONNECT */
    sb_link_down_t why;    /* ACT_RECONNECT */
    uint64_t msg;          /* ACT_STORE; ACT_SEND_BINARY when it is an ack */
    sb_link_msg_type_t type; /* ACT_DELIVER */
    char t[24];            /* ACT_SEND_BINARY: the "t" of the payload */
    sb_ms_t at;
} h_act_t;

typedef struct harness {
    sb_link_t link;
    sb_ms_t now;

    /* The action log. */
    h_act_t log[H_LOG_MAX];
    size_t log_len;
    unsigned long total_actions;

    /* Counters by kind. */
    unsigned connects, texts, binaries, pings, closes, reconnects, delivers, stores;
    unsigned paid_delivered, alert_delivered, ready_delivered;

    /* The last of each. */
    uint32_t last_conn;
    uint16_t last_close_code;
    uint32_t last_delay;
    sb_link_down_t last_why;
    sb_link_msg_t last_msg;      /* last delivered */
    sb_link_msg_t last_paid;     /* last delivered sale.paid */
    char last_text[H_TX_MAX];    /* last text frame the device sent */
    size_t last_text_len;
    char last_payload[H_TX_MAX]; /* payload of the last binary frame */
    size_t last_payload_len;
    uint8_t last_frame[H_TX_MAX];
    size_t last_frame_len;
    uint64_t stored_msg;
    bool has_stored;
    uint64_t acks[H_ACKS_MAX];
    size_t acks_len;

    /* Fault injection. */
    bool fail_hmac_dev, fail_hmac_key, fail_random, fail_store, fail_send_text, fail_send_binary;
    bool no_status;
    bool auto_pong;      /* h_advance answers every ping at once */
    uint32_t jitter_raw; /* the 32 bits the random source gives for jitter */
    bool fixed_nd;       /* use PV_ND as the device nonce */
    uint64_t rng;

    /* The application deals with a message at once, inside deliver. With hold
     * it does not: the test calls sb_link_handled. */
    bool hold;

    /* What deliver should do (to test sends from inside the callback). */
    void (*on_deliver)(struct harness *h, const sb_link_msg_t *m);
    void (*on_down)(struct harness *h); /* called from schedule_reconnect */
    void *user;

    /* The simulated server. */
    uint8_t k_dev[32];
    uint8_t srv_ns[16];
    uint8_t srv_nd[16];
    uint8_t srv_ctx[49];
    uint8_t srv_k_s[32];
    uint8_t srv_proof_s[32];
    bool srv_has_session;
    bool srv_device_proof_ok;
    bool srv_has_last;
    uint64_t srv_last; /* "last" in the hello */
    uint64_t srv_tx_seq;
    uint64_t srv_rx_seq;
    unsigned dev_frames_ok;  /* device frames whose tag the server accepted */
    unsigned dev_frames_bad;
    unsigned ns_counter;
} harness_t;

/* ---- log ------------------------------------------------------------ */

static inline h_act_t *h_log(harness_t *h, h_act_kind_t kind, uint32_t conn)
{
    h_act_t *a;

    if (h->log_len == H_LOG_MAX) { /* keep the newest: drop the oldest half */
        memmove(h->log, h->log + H_LOG_MAX / 2u, (H_LOG_MAX / 2u) * sizeof h->log[0]);
        h->log_len = H_LOG_MAX / 2u;
    }
    a = &h->log[h->log_len++];
    memset(a, 0, sizeof *a);
    a->kind = kind;
    a->conn = conn;
    a->at = h->now;
    h->total_actions++;
    return a;
}

static inline void h_clear_log(harness_t *h)
{
    h->log_len = 0;
}

/* Index of the first log entry of this kind at or after `from`, or -1. */
static inline int h_find(const harness_t *h, h_act_kind_t kind, size_t from)
{
    size_t i;

    for (i = from; i < h->log_len; i++) {
        if (h->log[i].kind == kind) {
            return (int)i;
        }
    }
    return -1;
}

/* Index of the first ack for msg at or after `from`, or -1. */
static inline int h_find_ack(const harness_t *h, uint64_t msg, size_t from)
{
    size_t i;

    for (i = from; i < h->log_len; i++) {
        if (h->log[i].kind == ACT_SEND_BINARY && strcmp(h->log[i].t, "ack") == 0 &&
            h->log[i].msg == msg) {
            return (int)i;
        }
    }
    return -1;
}

static inline unsigned h_count_acks(const harness_t *h, uint64_t msg)
{
    unsigned n = 0;
    size_t i;

    for (i = 0; i < h->acks_len; i++) {
        if (h->acks[i] == msg) {
            n++;
        }
    }
    return n;
}

/* ---- the fake platform ---------------------------------------------- */

static inline bool h_hmac_dev(void *ctx, const uint8_t *msg, size_t len, uint8_t out[32])
{
    harness_t *h = (harness_t *)ctx;

    if (h->fail_hmac_dev) {
        return false;
    }
    test_hmac(h->k_dev, 32, msg, len, out);
    return true;
}

static inline bool h_hmac_key(void *ctx, const uint8_t key[32], const uint8_t *head,
                              size_t head_len, const uint8_t *body, size_t body_len,
                              uint8_t out[32])
{
    harness_t *h = (harness_t *)ctx;
    test_hmac_t m;

    if (h->fail_hmac_key) {
        return false;
    }
    test_hmac_init(&m, key, 32);
    test_hmac_update(&m, head, head_len);
    test_hmac_update(&m, body, body_len);
    test_hmac_final(&m, out);
    return true;
}

static inline uint64_t h_next_rand(harness_t *h)
{
    /* splitmix64 */
    uint64_t z = (h->rng += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

static inline bool h_random(void *ctx, uint8_t *out, size_t len)
{
    harness_t *h = (harness_t *)ctx;
    size_t i;

    if (h->fail_random) {
        return false;
    }
    if (len == 4u) { /* the back-off jitter */
        out[0] = (uint8_t)(h->jitter_raw >> 24);
        out[1] = (uint8_t)(h->jitter_raw >> 16);
        out[2] = (uint8_t)(h->jitter_raw >> 8);
        out[3] = (uint8_t)h->jitter_raw;
        return true;
    }
    if (len == 16u && h->fixed_nd) {
        memcpy(out, PV_ND, 16);
        return true;
    }
    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)h_next_rand(h);
    }
    return true;
}

static inline bool h_store(void *ctx, uint64_t msg)
{
    harness_t *h = (harness_t *)ctx;
    h_act_t *a = h_log(h, ACT_STORE, h->link.conn);

    a->msg = msg;
    h->stores++;
    if (h->fail_store) {
        a->code = 1; /* marks a failed store in the log */
        return false;
    }
    h->stored_msg = msg;
    h->has_stored = true;
    return true;
}

static inline void h_connect(void *ctx, uint32_t conn)
{
    harness_t *h = (harness_t *)ctx;

    h_log(h, ACT_CONNECT, conn);
    h->connects++;
    h->last_conn = conn;
}

static inline bool h_send_text(void *ctx, uint32_t conn, const char *text, size_t len)
{
    harness_t *h = (harness_t *)ctx;

    h_log(h, ACT_SEND_TEXT, conn);
    h->texts++;
    if (h->fail_send_text) {
        return false;
    }
    h->last_text_len = len < H_TX_MAX - 1u ? len : H_TX_MAX - 1u;
    memcpy(h->last_text, text, h->last_text_len);
    h->last_text[h->last_text_len] = '\0';
    return true;
}

static inline bool h_send_binary(void *ctx, uint32_t conn, const uint8_t *data, size_t len)
{
    harness_t *h = (harness_t *)ctx;
    h_act_t *a = h_log(h, ACT_SEND_BINARY, conn);
    sb_json_val_t root, v;

    h->binaries++;
    if (h->fail_send_binary) {
        a->code = 1;
        return false;
    }
    h->last_frame_len = len < H_TX_MAX ? len : H_TX_MAX;
    memcpy(h->last_frame, data, h->last_frame_len);
    h->last_payload_len = 0;
    h->last_payload[0] = '\0';

    /* The server checks the tag with its own key and its own counter. */
    if (len >= 34u && len <= 32u + 4096u && h->srv_has_session) {
        uint8_t head[9];
        uint8_t want[32];
        test_hmac_t m;
        unsigned i;

        head[0] = 0x44;
        for (i = 0; i < 8u; i++) {
            head[1u + i] = (uint8_t)(h->srv_rx_seq >> (56u - 8u * i));
        }
        test_hmac_init(&m, h->srv_k_s, 32);
        test_hmac_update(&m, head, sizeof head);
        test_hmac_update(&m, data + 32, len - 32u);
        test_hmac_final(&m, want);
        if (memcmp(want, data, 32) == 0) {
            h->dev_frames_ok++;
            h->srv_rx_seq++;
        } else {
            h->dev_frames_bad++;
        }
    } else {
        h->dev_frames_bad++;
    }
    if (len >= 34u && len - 32u < H_TX_MAX) {
        h->last_payload_len = len - 32u;
        memcpy(h->last_payload, data + 32, h->last_payload_len);
        h->last_payload[h->last_payload_len] = '\0';
        if (sb_json_parse_object(data + 32, len - 32u, &root) &&
            sb_json_object_get(root, "t", &v) &&
            sb_json_get_string(v, a->t, sizeof a->t, NULL, NULL) && strcmp(a->t, "ack") == 0 &&
            sb_json_object_get(root, "msg", &v) && sb_json_get_uint(v, UINT64_MAX, &a->msg)) {
            if (h->acks_len < H_ACKS_MAX) {
                h->acks[h->acks_len++] = a->msg;
            }
        }
    }
    return true;
}

static inline void h_send_ping(void *ctx, uint32_t conn)
{
    harness_t *h = (harness_t *)ctx;

    h_log(h, ACT_PING, conn);
    h->pings++;
}

static inline void h_close(void *ctx, uint32_t conn, uint16_t code)
{
    harness_t *h = (harness_t *)ctx;
    h_act_t *a = h_log(h, ACT_CLOSE, conn);

    a->code = code;
    h->closes++;
    h->last_close_code = code;
    h->srv_has_session = false; /* the server side of that connection is gone */
}

static inline void h_reconnect(void *ctx, sb_link_down_t why, uint32_t delay_ms)
{
    harness_t *h = (harness_t *)ctx;
    h_act_t *a = h_log(h, ACT_RECONNECT, h->link.conn);

    a->why = why;
    a->delay = delay_ms;
    h->reconnects++;
    h->last_why = why;
    h->last_delay = delay_ms;
    h->srv_has_session = false;
    if (h->on_down != NULL) {
        h->on_down(h);
    }
}

static inline void h_deliver(void *ctx, const sb_link_msg_t *m)
{
    harness_t *h = (harness_t *)ctx;
    h_act_t *a = h_log(h, ACT_DELIVER, h->link.conn);

    a->type = m->type;
    h->delivers++;
    h->last_msg = *m;
    if (m->type == SB_LINK_MSG_SALE_PAID) {
        a->msg = m->u.sale_paid.msg;
        h->paid_delivered++;
        h->last_paid = *m;
    } else if (m->type == SB_LINK_MSG_ALERT) {
        a->msg = m->u.alert.msg;
        h->alert_delivered++;
    } else if (m->type == SB_LINK_MSG_READY) {
        h->ready_delivered++;
    }
    if (h->on_deliver != NULL) {
        h->on_deliver(h, m);
    }
    if (!h->hold && a->msg != 0u) {
        sb_link_handled(&h->link, a->msg, h->now);
    }
}

static inline bool h_get_status(void *ctx, sb_link_status_t *out)
{
    harness_t *h = (harness_t *)ctx;

    h_log(h, ACT_GET_STATUS, h->link.conn);
    if (h->no_status) {
        return false;
    }
    out->up_s = (uint32_t)(h->now / 1000u);
    out->rssi_dbm = -61;
    out->heap_bytes = 123456;
    out->power = SB_LINK_POWER_1500;
    out->reset = SB_LINK_RESET_POWERON;
    out->voice = "placeholder-1";
    return true;
}

static inline sb_link_io_t h_io(harness_t *h)
{
    sb_link_io_t io;

    memset(&io, 0, sizeof io);
    io.ctx = h;
    io.hmac_dev = h_hmac_dev;
    io.hmac_key = h_hmac_key;
    io.random = h_random;
    io.store_last_msg = h_store;
    io.connect = h_connect;
    io.send_text = h_send_text;
    io.send_binary = h_send_binary;
    io.send_ping = h_send_ping;
    io.close = h_close;
    io.schedule_reconnect = h_reconnect;
    io.deliver = h_deliver;
    io.get_status = h_get_status;
    return io;
}

/* A harness with the key and ID of the test vectors. */
static inline bool h_init_with(harness_t *h, bool has_last, uint64_t last_msg)
{
    sb_link_io_t io;
    sb_link_config_t cfg;

    memset(h, 0, sizeof *h);
    memcpy(h->k_dev, PV_K_DEV, 32);
    h->now = 1000;
    h->rng = 12345;
    h->jitter_raw = 200; /* 800 + 200 = 1000 permille: no jitter */
    io = h_io(h);
    cfg.device_id = PV_DEVICE_ID;
    cfg.fw_version = "0.1.0-test";
    cfg.has_last_msg = has_last;
    cfg.last_msg = last_msg;
    h->has_stored = has_last;
    h->stored_msg = last_msg;
    return sb_link_init(&h->link, &io, &cfg);
}

static inline bool h_init(harness_t *h)
{
    return h_init_with(h, false, 0);
}

/* ---- time ----------------------------------------------------------- */

/* Advance the clock in 50 ms steps, ticking the link at each one. */
static inline void h_advance(harness_t *h, uint64_t ms)
{
    sb_ms_t target = h->now + ms;

    while (h->now < target) {
        uint64_t step = target - h->now < 50u ? target - h->now : 50u;
        unsigned pings = h->pings;

        h->now += step;
        sb_link_tick(&h->link, h->now);
        if (h->auto_pong && h->pings != pings) {
            sb_link_on_pong(&h->link, h->link.conn, h->now);
        }
    }
}

/* ---- the simulated server ------------------------------------------- */

static inline void h_srv_text(harness_t *h, const char *text)
{
    sb_link_on_text(&h->link, h->link.conn, (const uint8_t *)text, strlen(text), h->now);
}

static inline void h_open(harness_t *h)
{
    h->srv_has_session = false;
    h->srv_tx_seq = 0;
    h->srv_rx_seq = 0;
    sb_link_on_open(&h->link, h->link.conn, true, h->now);
}

/* Server rule 1: send "challenge" with a fresh ns. */
static inline void h_challenge_with(harness_t *h, const uint8_t ns[16])
{
    char hex[33];
    char text[64];

    memcpy(h->srv_ns, ns, 16);
    test_hex(ns, 16, hex);
    snprintf(text, sizeof text, "{\"t\":\"challenge\",\"ns\":\"%s\"}", hex);
    h_srv_text(h, text);
}

static inline void h_challenge(harness_t *h)
{
    uint8_t ns[16];
    unsigned i;

    h->ns_counter++;
    for (i = 0; i < 16u; i++) {
        ns[i] = (uint8_t)(0xA0u + i + 31u * h->ns_counter);
    }
    h_challenge_with(h, ns);
}

static inline void h_srv_derive(harness_t *h, const char *label, uint8_t out[32])
{
    uint8_t msg[80];
    size_t n = strlen(label);

    memcpy(msg, label, n);
    msg[n] = 0;
    memcpy(msg + n + 1u, h->srv_ctx, 49);
    test_hmac(h->k_dev, 32, msg, n + 1u + 49u, out);
}

/*
 * Server rule 2: read the "hello" the device sent, check its fields and the
 * device proof, and derive the server proof and K_s. Returns true when the
 * hello is well-formed and its proof is right.
 */
static inline bool h_srv_take_hello(harness_t *h)
{
    sb_json_val_t root, v;
    char t[16], id[17], nd[33], proof[65], fw[40];
    uint8_t want[32], got[32];
    uint64_t ver = 0;

    h->srv_device_proof_ok = false;
    h->srv_has_last = false;
    if (!sb_json_parse_object((const uint8_t *)h->last_text, h->last_text_len, &root) ||
        !sb_json_object_get(root, "t", &v) || !sb_json_get_string(v, t, sizeof t, NULL, NULL) ||
        strcmp(t, "hello") != 0 || !sb_json_object_get(root, "v", &v) ||
        !sb_json_get_uint(v, 10, &ver) || ver != 1u || !sb_json_object_get(root, "id", &v) ||
        !sb_json_get_string(v, id, sizeof id, NULL, NULL) || !sb_link_is_hex(id, 16) ||
        !sb_json_object_get(root, "nd", &v) ||
        !sb_json_get_string(v, nd, sizeof nd, NULL, NULL) || !sb_link_is_hex(nd, 32) ||
        !sb_json_object_get(root, "proof", &v) ||
        !sb_json_get_string(v, proof, sizeof proof, NULL, NULL) || !sb_link_is_hex(proof, 64) ||
        !sb_json_object_get(root, "fw", &v) ||
        !sb_json_get_string(v, fw, sizeof fw, NULL, NULL) || strlen(fw) > 32u) {
        return false;
    }
    if (test_unhex(nd, h->srv_nd, 16) != 16 || test_unhex(proof, got, 32) != 32) {
        return false;
    }
    h->srv_has_last = sb_json_object_get(root, "last", &v) &&
                      sb_json_get_uint(v, SB_JSON_MAX_UINT, &h->srv_last);
    memcpy(h->srv_ctx, id, 16);
    h->srv_ctx[16] = 0;
    memcpy(h->srv_ctx + 17, h->srv_ns, 16);
    memcpy(h->srv_ctx + 33, h->srv_nd, 16);
    h_srv_derive(h, "upisb1/device-proof", want);
    if (memcmp(want, got, 32) != 0) {
        return false;
    }
    h->srv_device_proof_ok = true;
    h_srv_derive(h, "upisb1/server-proof", h->srv_proof_s);
    h_srv_derive(h, "upisb1/session-key", h->srv_k_s);
    h->srv_tx_seq = 0;
    h->srv_rx_seq = 0;
    h->srv_has_session = true;
    return true;
}

/* Server rule 4: send "welcome". */
static inline void h_welcome(harness_t *h)
{
    char hex[65];
    char text[96];

    test_hex(h->srv_proof_s, 32, hex);
    snprintf(text, sizeof text, "{\"t\":\"welcome\",\"proof\":\"%s\"}", hex);
    h_srv_text(h, text);
}

/* tag || payload for the server's next frame. Returns the frame length. */
static inline size_t h_srv_seal_with(const uint8_t k_s[32], uint64_t seq, const void *payload,
                                     size_t n, uint8_t *out)
{
    uint8_t head[9];
    test_hmac_t m;
    unsigned i;

    head[0] = 0x53;
    for (i = 0; i < 8u; i++) {
        head[1u + i] = (uint8_t)(seq >> (56u - 8u * i));
    }
    test_hmac_init(&m, k_s, 32);
    test_hmac_update(&m, head, sizeof head);
    test_hmac_update(&m, payload, n);
    test_hmac_final(&m, out);
    memcpy(out + 32, payload, n);
    return 32u + n;
}

/* Seal with the session and count the frame as sent. */
static inline size_t h_srv_seal(harness_t *h, const void *payload, size_t n, uint8_t *out)
{
    return h_srv_seal_with(h->srv_k_s, h->srv_tx_seq++, payload, n, out);
}

static inline void h_srv_frame(harness_t *h, const uint8_t *frame, size_t len)
{
    sb_link_on_binary(&h->link, h->link.conn, frame, len, h->now);
}

/* Send one authenticated message of any bytes. */
static inline void h_srv_send_n(harness_t *h, const void *payload, size_t n)
{
    static uint8_t frame[32 + 8192];

    if (n > 8192u) {
        return;
    }
    h_srv_frame(h, frame, h_srv_seal(h, payload, n, frame));
}

static inline void h_srv_send(harness_t *h, const char *json)
{
    h_srv_send_n(h, json, strlen(json));
}

#define H_READY_NO_SALE                                                              \
    "{\"t\":\"ready\",\"time\":1798156800,\"cfg\":{\"payee\":\"Test Shop\",\"min\":100," \
    "\"max\":10000000,\"ttl\":300,\"lang\":\"en+hi\"},\"sale\":null}"

/* The whole way from "connect was called" to SB_LINK_SYNCING. */
static inline bool h_handshake(harness_t *h)
{
    h_open(h);
    h_challenge(h);
    if (!h_srv_take_hello(h)) {
        return false;
    }
    h_welcome(h);
    return h->link.state == SB_LINK_SYNCING;
}

/* From stopped to SB_LINK_READY with no open sale. */
static inline bool h_bring_up(harness_t *h)
{
    if (h->link.state == SB_LINK_STOPPED) {
        sb_link_start(&h->link, h->now);
    }
    while (h->link.state == SB_LINK_WAITING) {
        h_advance(h, 50);
    }
    if (h->link.state != SB_LINK_CONNECTING || !h_handshake(h)) {
        return false;
    }
    h_srv_send(h, H_READY_NO_SALE);
    return h->link.state == SB_LINK_READY;
}

#endif /* LINK_HARNESS_H */
