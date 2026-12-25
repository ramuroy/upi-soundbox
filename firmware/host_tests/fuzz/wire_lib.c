/*
 * wire_lib.c - the device's side of the link as a library with plain
 * functions, so that diff_wire.py can give the same bytes to the C and to the
 * Python code. Not part of the firmware.
 *
 * Results: 1 taken, 0 ignored (an unknown type), otherwise the WebSocket close
 * code the device closes with.
 */
#include "fuzz.h"
#include "messages.h"

#include "link_harness.h"

/* What Python calls. */
size_t wire_messages(int table, size_t i, char *out, size_t cap);
size_t wire_mutate(uint64_t seed, uint8_t *buf, size_t len, size_t cap, int json);
int wire_payload(const uint8_t *p, size_t len, char *story, size_t cap);
void wire_start(void);
void wire_secrets(uint8_t k_s[32], uint8_t ns[16], uint8_t nd[16]);
int wire_challenge(const uint8_t *text, size_t len);
int wire_welcome(const uint8_t *text, size_t len, int *not_verified);
int wire_frame(uint64_t seq, const uint8_t *frame, size_t len);
size_t wire_hello(const char *fw, char *out, size_t cap);
size_t wire_send(int kind, uint64_t seq, const char *a, const char *b, uint64_t n, int64_t m,
                 uint8_t *out, size_t cap);

/* The device in the three states a server frame can meet, made once. */
static harness_t now_h;
static harness_t at_challenge;
static harness_t at_welcome;
static harness_t at_ready;

size_t wire_messages(int table, size_t i, char *out, size_t cap)
{
    const char *const *list = table == 0 ? MSG_SERVER : (table == 1 ? MSG_DEVICE : MSG_ODD);
    size_t count = table == 0 ? MSG_SERVER_COUNT : (table == 1 ? MSG_DEVICE_COUNT : MSG_ODD_COUNT);

    return i < count ? (size_t)snprintf(out, cap, "%s", list[i]) : 0u;
}

size_t wire_mutate(uint64_t seed, uint8_t *buf, size_t len, size_t cap, int json)
{
    fz_rng_t r;

    fz_rng_seed(&r, seed);
    return fz_mutate(&r, buf, len, cap, json != 0 ? FZ_JSON : FZ_BYTES);
}

/* Only the payload: what becomes of it once the tag has been accepted. */
int wire_payload(const uint8_t *p, size_t len, char *story, size_t cap)
{
    static sb_link_msg_t m;
    int got = sb_link_parse_server_message(p, len, &m);

    story[0] = '\0';
    if (got == 1) {
        msg_story(story, cap, &m);
    }
    return got < 0 ? (int)SB_LINK_CLOSE_MALFORMED : got;
}

void wire_start(void)
{
    (void)h_init(&now_h);
    sb_link_start(&now_h.link, now_h.now);
    h_open(&now_h);
    at_challenge = now_h;
    h_challenge(&now_h);
    at_welcome = now_h;
    (void)h_srv_take_hello(&now_h);
    h_welcome(&now_h);
    h_srv_send(&now_h, H_READY_NO_SALE);
    at_ready = now_h;
}

void wire_secrets(uint8_t k_s[32], uint8_t ns[16], uint8_t nd[16])
{
    memcpy(k_s, at_ready.srv_k_s, 32);
    memcpy(ns, at_ready.srv_ns, 16);
    memcpy(nd, at_ready.srv_nd, 16);
}

static int close_code(unsigned closes_before)
{
    return now_h.closes == closes_before ? 1 : (int)now_h.last_close_code;
}

int wire_challenge(const uint8_t *text, size_t len)
{
    now_h = at_challenge;
    sb_link_on_text(&now_h.link, now_h.link.conn, text, len, now_h.now);
    return close_code(at_challenge.closes);
}

int wire_welcome(const uint8_t *text, size_t len, int *not_verified)
{
    now_h = at_welcome;
    sb_link_on_text(&now_h.link, now_h.link.conn, text, len, now_h.now);
    *not_verified = now_h.reconnects != at_welcome.reconnects &&
                    now_h.last_why == SB_LINK_DOWN_NOT_VERIFIED;
    return close_code(at_welcome.closes);
}

int wire_frame(uint64_t seq, const uint8_t *frame, size_t len)
{
    int code;

    now_h = at_ready;
    now_h.link.rx_seq = seq;
    sb_link_on_binary(&now_h.link, now_h.link.conn, frame, len, now_h.now);
    code = close_code(at_ready.closes);
    if (code == 1 && now_h.delivers == at_ready.delivers && now_h.binaries == at_ready.binaries) {
        return 0;
    }
    return code;
}

size_t wire_hello(const char *fw, char *out, size_t cap)
{
    sb_link_io_t io = h_io(&now_h);
    sb_link_config_t cfg = { .device_id = PV_DEVICE_ID, .fw_version = fw };

    (void)h_init(&now_h);
    if (!sb_link_init(&now_h.link, &io, &cfg)) {
        return 0;
    }
    sb_link_start(&now_h.link, now_h.now);
    h_open(&now_h);
    h_challenge_with(&now_h, at_ready.srv_ns);
    return (size_t)snprintf(out, cap, "%.*s", (int)now_h.last_text_len, now_h.last_text);
}

/* A frame made by the device as its number seq. 0: it refuses to send this. */
size_t wire_send(int kind, uint64_t seq, const char *a, const char *b, uint64_t n, int64_t m,
                 uint8_t *out, size_t cap)
{
    sb_link_status_t st = { 0 };
    bool sent = false;

    now_h = at_ready;
    now_h.link.tx_seq = seq;
    switch (kind) {
    case 0: sent = sb_link_send_sale_create(&now_h.link, a, n); break;
    case 1: sent = sb_link_send_sale_cancel(&now_h.link, a); break;
    case 2: sent = sb_link_send_ota_result(&now_h.link, a, (n & 1u) != 0u, b); break;
    default:
        st.up_s = (uint32_t)n;
        st.heap_bytes = (uint32_t)(n >> 32);
        st.rssi_dbm = (int32_t)m;
        st.power = (sb_link_power_t)(n % 3u);
        st.reset = (sb_link_reset_t)(n % 6u);
        st.voice = a;
        sent = sb_link_send_status(&now_h.link, &st);
        break;
    }
    if (!sent || now_h.last_frame_len > cap) {
        return 0;
    }
    memcpy(out, now_h.last_frame, now_h.last_frame_len);
    return now_h.last_frame_len;
}
