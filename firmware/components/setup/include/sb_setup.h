/*
 * sb_setup.h - first-time Wi-Fi set-up (docs/architecture.md section 6.5).
 *
 * The steps:
 *   JOIN_AP    the screen shows a Wi-Fi QR for the device's own access point
 *   OPEN_PAGE  a phone has joined: the screen shows the page address as a QR
 *   TRYING     a form came in: the device joins that network
 *   CHECKING   it has an address there: can it reach the backend?
 *   DONE       yes. The caller turns the access point off.
 *   FAILED     no: the reason is on the screen and on the page; the access
 *              point stays up, so the form can be sent again.
 *
 * Rules, where the architecture leaves them open:
 *   - It opens when no Wi-Fi is stored, or from Menu > Wi-Fi.
 *   - Opened from the menu it closes by itself after SB_SETUP_IDLE_MS without
 *     anything happening. With no Wi-Fi stored it stays open: the device can
 *     do nothing else.
 *   - The access point's password is new each time it opens.
 *   - The network's name and password are stored when the device has an
 *     address on it, which proves them right, even if the backend does not
 *     answer (the shop's internet may be down that day).
 *   - From then on that network is tried for ever, whatever the screen shows:
 *     a router that restarts during the set-up must not strand the device. If
 *     another network is tried and fails, the device goes back to it. As soon
 *     as the backend answers, the set-up is over.
 *   - The form must carry the token of this set-up, which is only in the
 *     page. So a web page from elsewhere, open on the same phone, cannot
 *     send a form behind the shopkeeper's back.
 */
#ifndef SB_SETUP_H
#define SB_SETUP_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_SETUP_SSID_BYTES 32u
#define SB_SETUP_PASS_BYTES 64u /* 8 to 63 characters, or 64 hex digits */
#define SB_SETUP_SSID_SIZE (SB_SETUP_SSID_BYTES + 1u)
#define SB_SETUP_PASS_SIZE (SB_SETUP_PASS_BYTES + 1u)

#define SB_SETUP_AP_PASS_CHARS 12u /* 32 symbols each: 60 bits */
#define SB_SETUP_TOKEN_CHARS 16u
#define SB_SETUP_AP_SSID_SIZE 24u

#define SB_SETUP_IDLE_MS 600000u  /* opened from the menu: 10 minutes */
#define SB_SETUP_JOIN_MS 30000u   /* joining the shop's network */
#define SB_SETUP_CHECK_MS 60000u  /* reaching the backend */
#define SB_SETUP_FORM_MAX 1024u   /* longest form accepted, in bytes */

/* "WIFI:T:WPA;S:...;P:...;;" with every character escaped. */
#define SB_SETUP_QR_SIZE (2u * SB_SETUP_AP_SSID_SIZE + 2u * SB_SETUP_AP_PASS_CHARS + 24u)

typedef enum {
    SB_SETUP_OFF = 0,
    SB_SETUP_JOIN_AP,
    SB_SETUP_OPEN_PAGE,
    SB_SETUP_TRYING,
    SB_SETUP_CHECKING,
    SB_SETUP_DONE,
    SB_SETUP_FAILED
} sb_setup_step_t;

typedef enum {
    SB_SETUP_WHY_NONE = 0,
    SB_SETUP_WHY_NOT_FOUND,  /* no network of that name */
    SB_SETUP_WHY_PASSWORD,   /* the network refused the password */
    SB_SETUP_WHY_NO_ADDRESS, /* joined, but no address / timed out */
    SB_SETUP_WHY_SERVER      /* on the network, but the backend did not answer */
} sb_setup_why_t;

typedef struct {
    char ssid[SB_SETUP_SSID_SIZE];
    char pass[SB_SETUP_PASS_SIZE]; /* empty: an open network */
} sb_setup_form_t;

typedef struct {
    sb_setup_step_t step;
    sb_setup_why_t why;
    bool from_menu;
    bool stored;      /* a network was stored during this set-up */
    sb_ms_t deadline; /* 0: none */
    char ap_ssid[SB_SETUP_AP_SSID_SIZE];
    char ap_pass[SB_SETUP_AP_PASS_CHARS + 1u];
    char token[SB_SETUP_TOKEN_CHARS + 1u];
} sb_setup_t;

/* What the caller must do after an event. */
typedef enum {
    SB_SETUP_DO_NOTHING = 0,
    SB_SETUP_DO_STORE, /* the credentials work: store them, start the link */
    SB_SETUP_DO_STOP,  /* give up on the network being tried; if stored is set,
                        * join the stored one again */
    SB_SETUP_DO_CLOSE  /* access point off; set-up is over */
} sb_setup_do_t;

/*
 * Open the set-up. random must be SB_SETUP_RANDOM_BYTES fresh random bytes;
 * device_id is the 16-character ID, whose last four characters name the
 * access point ("soundbox-cdef").
 */
#define SB_SETUP_RANDOM_BYTES (SB_SETUP_AP_PASS_CHARS + SB_SETUP_TOKEN_CHARS)
void sb_setup_open(sb_setup_t *s, const char *device_id, const uint8_t *random, bool from_menu,
                   sb_ms_t now);

/* Close it at once (Cancel, from the menu only) and wipe the password. */
void sb_setup_close(sb_setup_t *s);

bool sb_setup_is_open(const sb_setup_t *s);

/* Events. */
void sb_setup_on_phone(sb_setup_t *s, bool joined, sb_ms_t now);
/* A valid form. Returns false when one is already being tried. */
bool sb_setup_on_form(sb_setup_t *s, sb_ms_t now);
sb_setup_do_t sb_setup_on_address(sb_setup_t *s, sb_ms_t now);
sb_setup_do_t sb_setup_on_join_failed(sb_setup_t *s, sb_setup_why_t why, sb_ms_t now);
/* The backend answered (its proof was accepted, or it refused the device). */
sb_setup_do_t sb_setup_on_server(sb_setup_t *s, sb_ms_t now);
sb_setup_do_t sb_setup_tick(sb_setup_t *s, sb_ms_t now);

/* The text of the Wi-Fi QR for the device's access point. */
bool sb_setup_wifi_qr(const sb_setup_t *s, char *out, size_t cap);

/*
 * Read an application/x-www-form-urlencoded body with the fields s (network),
 * p (password) and k (token). Returns false, and clears *out, unless the
 * token is right, the name is 1 to 32 bytes and the password is empty, 8 to
 * 63 printable ASCII characters or 64 hex digits. Fields may not repeat.
 */
bool sb_setup_parse_form(const sb_setup_t *s, const char *body, size_t len, sb_setup_form_t *out);

const char *sb_setup_why_text(sb_setup_why_t why);

/* ---- the page ------------------------------------------------------- */

typedef struct {
    char ssid[SB_SETUP_SSID_SIZE]; /* as received over the air: not trusted */
    int8_t rssi_dbm;
    bool open; /* no password */
} sb_setup_net_t;

/* Takes the next piece of the page. Return false to stop. */
typedef bool (*sb_setup_emit_fn)(void *ctx, const char *text, size_t len);

/* Write the page: the list of networks, a field for another name, and the
 * password. Names are escaped. Returns false if emit did. */
bool sb_setup_page(const sb_setup_t *s, const sb_setup_net_t *nets, size_t count,
                   sb_setup_emit_fn emit, void *ctx);

/* The answer to a form: "look at the device's screen", or why it was refused. */
bool sb_setup_page_result(bool accepted, sb_setup_emit_fn emit, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* SB_SETUP_H */
