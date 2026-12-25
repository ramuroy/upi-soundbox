/*
 * sb_link.h - the device side of the device link (docs/protocol.md, v1).
 *
 * A state machine with no transport, no clock and no crypto of its own.
 * The platform layer feeds it events:
 *     sb_link_on_open / on_text / on_binary / on_pong / on_closed / tick
 * and it answers through the callbacks in sb_link_io_t:
 *     connect, send_text, send_binary, send_ping, close,
 *     schedule_reconnect, deliver, store_last_msg, ...
 *
 * What it implements:
 *   - the three-message handshake with a constant-time check of the server
 *     proof, and the session key K_s (protocol section 3);
 *   - authenticated frames: tag = HMAC(K_s, dir || seq || payload), one
 *     counter per direction, every receiver rule of section 4;
 *   - strict checking of every server message against the field rules of
 *     section 5 (see "Field rules" below);
 *   - reliable messages (section 6): each is delivered once and then waits,
 *     in memory, until the application says that it is dealt with
 *     (sb_link_handled: a payment has been heard). Then the number is stored
 *     through store_last_msg, and only then acknowledged. A repeat of a
 *     waiting message is ignored; a repeat of a handled one is acked again;
 *   - "last" in "hello" (section 3): the highest number handled, so that the
 *     server can notice a clash of numbers;
 *   - keepalive pings, the reconnect back-off with jitter, and the close
 *     codes (sections 7 and 8).
 *
 * Keys. K_dev never enters this code: hmac_dev computes with it (on the
 * ESP32-S3 that is the eFuse HMAC peripheral). K_s lives in sb_link_t from
 * the moment the server proof is accepted until the connection ends, and is
 * then overwritten.
 *
 * Calling rules.
 *   - One thread at a time. Callbacks run inside the sb_link_* call that
 *     caused them.
 *   - A callback may call the sb_link_send_* functions, sb_link_handled and
 *     the getters. It must not call sb_link_on_*, sb_link_tick, sb_link_start
 *     or sb_link_stop.
 *   - Every connection attempt has a number, conn. The link passes it to
 *     connect and the platform passes it back with every event of that
 *     connection. Events that carry an old number are ignored, so a frame
 *     that was still in a queue when the link gave up on its connection can
 *     never be counted against the next one.
 *   - After the link calls close, it has already forgotten that connection.
 *     The platform tears the socket down; it need not report it closed.
 *
 * Field rules applied to server messages (section 5.2). A message that
 * breaks one closes the connection with code 4400:
 *   - integers are JSON integers written without sign, fraction or
 *     exponent, at most 2^53 - 1;
 *   - msg: at least 1;
 *   - amount: 1 .. SB_PAISE_HARD_MAX (0 allowed in "alert");
 *   - ttl, age: at most 2^32 - 1 seconds; size: 1 .. 2^32 - 1;
 *   - ref: 16 lowercase hex; sha256: 64 lowercase hex;
 *   - sale: 1 to 40 characters; payee, payer, version: at most 32
 *     characters (payer may be absent or null); upi: 1 to 512 bytes and
 *     starts with "upi://"; url: starts with "https://", at most 512 bytes;
 *   - cfg.min <= cfg.max, both amounts; cfg.lang is "en", "hi" or "en+hi";
 *     cfg.test, when it is there, is true or false;
 *   - code and reason are one of the listed words;
 *   - a "character" is a Unicode code point; strings are valid UTF-8 with
 *     no U+0000;
 *   - no duplicate keys anywhere; unknown fields are ignored; an unknown
 *     "t" is ignored.
 */
#ifndef SB_LINK_H
#define SB_LINK_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- sizes and times (protocol.md) ---------------------------------- */

#define SB_LINK_TAG_LEN 32u
#define SB_LINK_KEY_LEN 32u
#define SB_LINK_NONCE_LEN 16u
#define SB_LINK_MAX_PAYLOAD 4096u                  /* section 4 */
#define SB_LINK_MIN_FRAME (SB_LINK_TAG_LEN + 2u)   /* a tag and "{}" */
#define SB_LINK_MAX_FRAME (SB_LINK_TAG_LEN + SB_LINK_MAX_PAYLOAD)
#define SB_LINK_MAX_HANDSHAKE_TEXT 512u            /* longest handshake text accepted */
#define SB_LINK_TX_PAYLOAD_MAX 768u                /* longest payload the device sends */

#define SB_LINK_ID_HEX 16u      /* device ID and ref: 16 hex characters */
#define SB_LINK_SALE_ID_CHARS 40u
#define SB_LINK_NAME_CHARS 32u  /* payee, payer, fw, version */
#define SB_LINK_UPI_BYTES 512u
#define SB_LINK_URL_BYTES 512u
#define SB_LINK_DETAIL_CHARS 64u

/* Buffer sizes with the NUL. One code point is at most 4 bytes of UTF-8. */
#define SB_LINK_REF_SIZE (SB_LINK_ID_HEX + 1u)
#define SB_LINK_SALE_ID_SIZE (SB_LINK_SALE_ID_CHARS * 4u + 1u)
#define SB_LINK_NAME_SIZE (SB_LINK_NAME_CHARS * 4u + 1u)
#define SB_LINK_UPI_SIZE (SB_LINK_UPI_BYTES + 1u)
#define SB_LINK_URL_SIZE (SB_LINK_URL_BYTES + 1u)

#define SB_LINK_HANDSHAKE_TIMEOUT_MS 12000u /* server closes at 10 s (4408); the device waits 2 s more */
#define SB_LINK_CONNECT_TIMEOUT_MS 30000u   /* TCP + TLS + WebSocket upgrade */
#define SB_LINK_READY_TIMEOUT_MS 30000u     /* after welcome: longest silence before "ready" */
#define SB_LINK_PING_INTERVAL_MS 20000u     /* section 7 */
#define SB_LINK_PONG_TIMEOUT_MS 10000u      /* section 7 */
#define SB_LINK_STATUS_INTERVAL_MS 300000u  /* section 5.1: every 5 minutes */
#define SB_LINK_STABLE_MS 60000u            /* section 7: back-off resets after this */
#define SB_LINK_RETRY_REFUSED_MS 30000u     /* section 8, code 4401 */
#define SB_LINK_RETRY_RATE_MS 60000u        /* section 8, code 4429 */
#define SB_LINK_JITTER_PERMILLE 200u        /* section 7: +/- 20 % */
#define SB_LINK_STORE_RETRY_MS 1000u        /* after a failed store_last_msg */

/* Reliable messages that can wait to be handled. When one more arrives, the
 * link closes the connection, and the server sends that one again later. */
#define SB_LINK_WAITING_MAX 64u

/* Close codes (section 8, plus the standard ones). */
#define SB_LINK_CLOSE_NORMAL 1000u
#define SB_LINK_CLOSE_GOING_AWAY 1001u
#define SB_LINK_CLOSE_PROTOCOL 1002u /* sent when the server did not select "upisb.v1" */
#define SB_LINK_CLOSE_ABNORMAL 1006u /* never sent; the platform reports it for a dropped socket */
#define SB_LINK_CLOSE_RESTART 1012u
#define SB_LINK_CLOSE_MALFORMED 4400u
#define SB_LINK_CLOSE_REFUSED 4401u
#define SB_LINK_CLOSE_BAD_TAG 4403u
#define SB_LINK_CLOSE_HS_TIMEOUT 4408u
#define SB_LINK_CLOSE_REPLACED 4409u
#define SB_LINK_CLOSE_RATE 4429u

/* ---- messages from the server --------------------------------------- */

typedef enum {
    SB_LINK_MSG_READY = 1,
    SB_LINK_MSG_SALE_QR,
    SB_LINK_MSG_SALE_REJECTED,
    SB_LINK_MSG_SALE_CLOSED,
    SB_LINK_MSG_SALE_PAID,
    SB_LINK_MSG_ALERT,
    SB_LINK_MSG_OTA_OFFER
} sb_link_msg_type_t;

typedef enum {
    SB_LINK_REJECT_AMOUNT = 0,
    SB_LINK_REJECT_BUSY,
    SB_LINK_REJECT_GATEWAY,
    SB_LINK_REJECT_DISABLED,
    SB_LINK_REJECT_RATE
} sb_link_reject_t;

typedef enum {
    SB_LINK_CLOSED_EXPIRED = 0,
    SB_LINK_CLOSED_CANCELLED,
    SB_LINK_CLOSED_FAILED,
    SB_LINK_CLOSED_UNKNOWN /* the gateway could not say whether it was paid */
} sb_link_closed_t;

typedef enum {
    SB_LINK_ALERT_MISMATCH = 0,
    SB_LINK_ALERT_ORPHAN
} sb_link_alert_t;

/* An open sale: the body of sale.qr, and "sale" inside ready. */
typedef struct {
    char sale[SB_LINK_SALE_ID_SIZE];
    char ref[SB_LINK_REF_SIZE];
    sb_paise_t amount;
    char upi[SB_LINK_UPI_SIZE]; /* draw these upi_len bytes exactly */
    size_t upi_len;
    uint32_t ttl_s;
} sb_link_sale_t;

typedef struct {
    char payee[SB_LINK_NAME_SIZE];
    sb_paise_t min;
    sb_paise_t max;
    uint32_t ttl_s;
    sb_lang_mode_t lang;
    bool test; /* the payment gateway is a test one: no real money moves */
} sb_link_cfg_t;

typedef struct {
    sb_link_msg_type_t type;
    union {
        struct {
            uint64_t time; /* Unix time, seconds */
            sb_link_cfg_t cfg;
            bool has_sale;
            sb_link_sale_t sale;
            bool has_closed; /* the device's last sale that ended unpaid */
            char closed_sale[SB_LINK_SALE_ID_SIZE];
            sb_link_closed_t closed_reason;
        } ready;
        sb_link_sale_t sale_qr;
        struct {
            char ref[SB_LINK_REF_SIZE];
            sb_link_reject_t code;
        } sale_rejected;
        struct {
            char sale[SB_LINK_SALE_ID_SIZE];
            sb_link_closed_t reason;
        } sale_closed;
        struct {
            uint64_t msg;
            char sale[SB_LINK_SALE_ID_SIZE];
            char ref[SB_LINK_REF_SIZE];
            sb_paise_t amount;
            bool late;
            uint32_t age_s;
            bool has_payer;
            char payer[SB_LINK_NAME_SIZE];
        } sale_paid;
        struct {
            uint64_t msg;
            sb_link_alert_t code;
            sb_paise_t amount;
        } alert;
        struct {
            char version[SB_LINK_NAME_SIZE];
            char url[SB_LINK_URL_SIZE];
            uint8_t sha256[32];
            uint32_t size;
        } ota_offer;
    } u;
} sb_link_msg_t;

/* ---- messages to the server ----------------------------------------- */

typedef enum {
    SB_LINK_POWER_DEFAULT = 0, /* "default" */
    SB_LINK_POWER_1500,        /* "1500" */
    SB_LINK_POWER_3000         /* "3000" */
} sb_link_power_t;

typedef enum {
    SB_LINK_RESET_POWERON = 0,
    SB_LINK_RESET_SOFTWARE,
    SB_LINK_RESET_WATCHDOG,
    SB_LINK_RESET_BROWNOUT,
    SB_LINK_RESET_PANIC,
    SB_LINK_RESET_OTHER
} sb_link_reset_t;

typedef struct {
    uint32_t up_s;         /* uptime in seconds */
    int32_t rssi_dbm;
    uint32_t heap_bytes;   /* lowest free heap */
    sb_link_power_t power;
    sb_link_reset_t reset;
    const char *voice;     /* voice-pack version, at most 32 characters */
} sb_link_status_t;

/* ---- state ---------------------------------------------------------- */

typedef enum {
    SB_LINK_STOPPED = 0, /* sb_link_start not called, or sb_link_stop called */
    SB_LINK_WAITING,     /* waiting out a reconnect delay */
    SB_LINK_CONNECTING,  /* connect was called; no WebSocket yet */
    SB_LINK_CHALLENGE,   /* WebSocket open; waiting for "challenge" */
    SB_LINK_WELCOME,     /* "hello" sent; waiting for "welcome" */
    SB_LINK_SYNCING,     /* server verified; waiting for "ready" */
    SB_LINK_READY        /* "ready" received: the application may send */
} sb_link_state_t;

/* Why a connection or an attempt ended. */
typedef enum {
    SB_LINK_DOWN_STARTING = 0,   /* first connection after sb_link_start */
    SB_LINK_DOWN_CLOSED,         /* the peer or the network closed it */
    SB_LINK_DOWN_CONNECT_TIMEOUT,
    SB_LINK_DOWN_NO_SUBPROTOCOL, /* the server did not select "upisb.v1" */
    SB_LINK_DOWN_HANDSHAKE,      /* malformed or late handshake message */
    SB_LINK_DOWN_NOT_VERIFIED,   /* wrong server proof: show "Server not verified" */
    SB_LINK_DOWN_NOT_REGISTERED, /* close code 4401: show "Device not registered" */
    SB_LINK_DOWN_RATE_LIMITED,   /* close code 4429 */
    SB_LINK_DOWN_REPLACED,       /* close code 4409 */
    SB_LINK_DOWN_MALFORMED,      /* the device closed with 4400 */
    SB_LINK_DOWN_BAD_TAG,        /* the device closed with 4403 */
    SB_LINK_DOWN_NO_PONG,
    SB_LINK_DOWN_NO_READY,
    SB_LINK_DOWN_SEND_FAILED,    /* send_text or send_binary returned false */
    SB_LINK_DOWN_BEHIND,         /* SB_LINK_WAITING_MAX messages wait to be handled */
    SB_LINK_DOWN_INTERNAL        /* an HMAC or random callback failed */
} sb_link_down_t;

/* ---- what the platform layer provides ------------------------------- */

typedef struct {
    void *ctx; /* passed back as the first argument of every callback */

    /*
     * HMAC-SHA256 of msg under the device key K_dev. On real hardware: the
     * eFuse HMAC peripheral, so the key is never in RAM. msg is at most
     * 128 bytes. Returns false on failure.
     */
    bool (*hmac_dev)(void *ctx, const uint8_t *msg, size_t len, uint8_t out[SB_LINK_TAG_LEN]);

    /*
     * HMAC-SHA256 under a 32-byte key held in RAM (the session key), over
     * head followed by body. head is 9 bytes (dir || seq); body is the
     * payload, up to 4096 bytes. Two parts, so that a received frame need
     * not be copied. Returns false on failure.
     */
    bool (*hmac_key)(void *ctx, const uint8_t key[SB_LINK_KEY_LEN], const uint8_t *head,
                     size_t head_len, const uint8_t *body, size_t body_len,
                     uint8_t out[SB_LINK_TAG_LEN]);

    /*
     * Fill out with len bytes from a cryptographic random source (the
     * device nonce and sale references depend on it). Returns false if no
     * such source is ready.
     */
    bool (*random)(void *ctx, uint8_t *out, size_t len);

    /*
     * Store the highest reliable-message number handled, so that it
     * survives a restart (NVS). Return true only when it is safely written.
     * The link sends the ack only after this returns true, and tries again
     * every second until it does.
     */
    bool (*store_last_msg)(void *ctx, uint64_t msg);

    /* Open the WebSocket (TLS, path /device/v1, subprotocol upisb.v1). */
    void (*connect)(void *ctx, uint32_t conn);

    /* Send one text / binary frame. Return false if it could not be queued. */
    bool (*send_text)(void *ctx, uint32_t conn, const char *text, size_t len);
    bool (*send_binary)(void *ctx, uint32_t conn, const uint8_t *data, size_t len);

    /* Send a WebSocket ping. */
    void (*send_ping)(void *ctx, uint32_t conn);

    /* Close the connection (or give up the attempt) with this close code. */
    void (*close)(void *ctx, uint32_t conn, uint16_t code);

    /*
     * The link is down and will call connect again after delay_ms. For the
     * screen ("Reconnecting...", "Server not verified", "Device not
     * registered") and for logs. The link keeps the time itself: do not
     * connect from here.
     */
    void (*schedule_reconnect)(void *ctx, sb_link_down_t why, uint32_t delay_ms);

    /*
     * A checked message from the server, from a frame whose tag was
     * accepted. For sale.paid and alert it is called once per message
     * number, and the application must answer each of them with
     * sb_link_handled: during this call, or later when the sound has ended.
     * The pointer is valid only during the call.
     */
    void (*deliver)(void *ctx, const sb_link_msg_t *msg);

    /*
     * Fill in a health report (sent after "ready" and every 5 minutes).
     * May be NULL; return false to skip one report.
     */
    bool (*get_status)(void *ctx, sb_link_status_t *out);
} sb_link_io_t;

typedef struct {
    const char *device_id;  /* 16 lowercase hex characters */
    const char *fw_version; /* 1 to 32 printable ASCII characters */
    bool has_last_msg;      /* false on a device that has never stored one */
    uint64_t last_msg;      /* the number last given to store_last_msg */
} sb_link_config_t;

/* A reliable message that was delivered and is not stored yet. */
typedef struct {
    uint64_t msg;
    bool done; /* handled; waiting for an earlier one, or for the flash */
} sb_link_waiting_t;

typedef struct {
    sb_link_io_t io;
    char device_id[SB_LINK_REF_SIZE];
    char fw[SB_LINK_NAME_CHARS + 1u];

    sb_link_state_t state;
    uint32_t conn;       /* number of the current connection attempt */
    sb_ms_t seen_now;    /* the latest time any event carried */
    sb_ms_t deadline;    /* meaning depends on the state */
    sb_ms_t verified_at; /* when the server proof was accepted */
    sb_ms_t next_ping_at;
    sb_ms_t pong_deadline;
    sb_ms_t next_status_at;
    bool ping_outstanding;
    uint8_t backoff_step; /* index into the delay table */

    /* Handshake: ASCII(id) || 0x00 || ns || nd. Wiped after use. */
    uint8_t hs_ctx[SB_LINK_ID_HEX + 1u + 2u * SB_LINK_NONCE_LEN];

    /* The session. Wiped when the connection ends. */
    uint8_t k_s[SB_LINK_KEY_LEN];
    uint64_t rx_seq;
    uint64_t tx_seq;

    /* Reliable messages. */
    bool has_handled;
    uint64_t handled_msg; /* highest number handled and safely stored */
    sb_link_waiting_t waiting[SB_LINK_WAITING_MAX]; /* in the order of msg */
    uint8_t waiting_count;
    sb_ms_t store_again_at; /* 0: the last store went well */

    sb_link_cfg_t cfg; /* from the last "ready"; protocol defaults before */
    bool has_cfg;

    /* Counters for the health screen and the tests. */
    uint32_t stat_frames_ok;
    uint32_t stat_frames_bad;
    uint32_t stat_duplicates;

    sb_link_msg_t rx_msg;
    uint8_t tx[SB_LINK_TAG_LEN + SB_LINK_TX_PAYLOAD_MAX + 1u];
} sb_link_t;

/* ---- life cycle ----------------------------------------------------- */

/*
 * Returns false (and leaves the link stopped and unusable) if a required
 * callback is missing or the device ID or firmware version is not valid.
 * get_status is the only optional callback.
 */
bool sb_link_init(sb_link_t *l, const sb_link_io_t *io, const sb_link_config_t *cfg);

/* Start connecting now (call when the network is up). */
void sb_link_start(sb_link_t *l, sb_ms_t now);

/* Close any connection with code 1000, wipe the session key and stay down. */
void sb_link_stop(sb_link_t *l);

/* ---- events from the transport -------------------------------------- */

/* The WebSocket is open. subprotocol_ok: the server selected "upisb.v1". */
void sb_link_on_open(sb_link_t *l, uint32_t conn, bool subprotocol_ok, sb_ms_t now);
void sb_link_on_text(sb_link_t *l, uint32_t conn, const uint8_t *data, size_t len, sb_ms_t now);
void sb_link_on_binary(sb_link_t *l, uint32_t conn, const uint8_t *data, size_t len, sb_ms_t now);
void sb_link_on_pong(sb_link_t *l, uint32_t conn, sb_ms_t now);
/* The connection ended or could not be made. Use 1006 when there is no close code. */
void sb_link_on_closed(sb_link_t *l, uint32_t conn, uint16_t code, sb_ms_t now);

/* Call at least every 250 ms. Runs every timer. */
void sb_link_tick(sb_link_t *l, sb_ms_t now);

/*
 * The reliable message msg is dealt with: its announcement has been heard to
 * the end, or it needs none. Stores the number and sends the ack, as soon as
 * every earlier message is handled too. May be called from deliver, and also
 * while there is no connection: the server then learns it on the next one.
 * A number that is not waiting is ignored.
 */
void sb_link_handled(sb_link_t *l, uint64_t msg, sb_ms_t now);

/* ---- sending -------------------------------------------------------- */

/*
 * Each returns true when the frame was handed to send_binary. They return
 * false, and send nothing, unless the state is SB_LINK_READY and the
 * arguments obey the field rules of protocol section 5.1.
 */
bool sb_link_send_sale_create(sb_link_t *l, const char *ref, sb_paise_t amount);
bool sb_link_send_sale_cancel(sb_link_t *l, const char *sale);
bool sb_link_send_status(sb_link_t *l, const sb_link_status_t *st);
bool sb_link_send_ota_result(sb_link_t *l, const char *version, bool ok, const char *detail);

/* ---- getters -------------------------------------------------------- */

sb_link_state_t sb_link_state(const sb_link_t *l);
bool sb_link_is_ready(const sb_link_t *l);
/* The limits and names from the last "ready". NULL before the first one. */
const sb_link_cfg_t *sb_link_cfg(const sb_link_t *l);
/* How many reliable messages have been delivered and are not handled. */
unsigned sb_link_waiting(const sb_link_t *l);

/* ---- helpers shared with other components and the tests ------------- */

/* Compare n bytes in constant time. */
bool sb_link_ct_equal(const uint8_t *a, const uint8_t *b, size_t n);
/* Overwrite n bytes with zeros in a way the compiler may not remove. */
void sb_link_wipe(void *p, size_t n);
/* True for exactly n lowercase hex characters followed by NUL. */
bool sb_link_is_hex(const char *s, size_t n);
/* Write 2 * len lowercase hex characters and a NUL. */
void sb_link_hex(const uint8_t *in, size_t len, char *out);

/*
 * Parse and check one server payload (already authenticated) into out.
 * Returns 1 for a known message, 0 for an unknown "t" (to be ignored) and
 * -1 for a payload that must close the connection with 4400.
 */
int sb_link_parse_server_message(const uint8_t *payload, size_t len, sb_link_msg_t *out);

#ifdef __cplusplus
}
#endif

#endif /* SB_LINK_H */
