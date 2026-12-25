/*
 * sb_sale.h - the sale state machine of the device.
 *
 * States and transitions are those of docs/architecture.md section 6.3.
 * The rules of docs/protocol.md section 5.3 are enforced here:
 *
 *   R1  The amount must match. If sale.qr or sale.paid carries an amount
 *       other than the one this device asked for, the device shows
 *       "Amount mismatch" and announces nothing.
 *   R2  A payment is announced only from a sale.paid message. No key, timer,
 *       link event or other message ever produces a payment announcement or
 *       the PAID state.
 *   R3  Expiry belongs to the server. The countdown is for display. At zero
 *       the device shows "Checking payment..." and waits.
 *   R4  The device never says a sale was unpaid on its own. CLOSED is
 *       entered only on the server's word: sale.closed, or "ready" that
 *       lists no open sale. While the link is down nothing can lead there.
 *
 * Inputs:  sb_sale_on_key, sb_sale_on_message, sb_sale_on_link_down,
 *          sb_sale_tick.
 * Outputs: the callbacks in sb_sale_io_t: show (a description of the
 *          screen), announce (what to say or beep), send_create and
 *          send_cancel (to the link), menu.
 *
 * sb_sale_on_message must be given only messages that the link delivered
 * (sb_link's deliver callback): that is what makes them authenticated, and
 * for sale.paid and alert, delivered once per message number.
 *
 * Things the two documents leave open, and what this code does:
 *   - Enter while the link is down: REQUESTING, as the table says. The
 *     request is sent if the link comes up; after 10 s it is ERROR.
 *   - "ready" lists no open sale while a QR is showing: CLOSED, the same as
 *     the table's rule for CHECKING. It is the server's word.
 *   - "ready" lists this device's sale while it is CHECKING and seconds
 *     remain: back to SHOWING, because the server says it can still be paid.
 *   - "ready" lists an open sale while the amount screen is up and nothing
 *     is being typed (a restart during a sale): it is shown again. If the
 *     device does not remember the sale, the amount in "ready" becomes the
 *     amount "asked for"; if it does, R1 applies as for sale.qr.
 *   - An open sale the device has given up on (the request timed out), or
 *     one that arrives while something else is on the screen: sale.cancel is
 *     sent for it, so that no QR stays payable unseen.
 *   - sale.paid for a sale that is not on the screen (a late payment, or one
 *     confirmed while the device was off): announced, and shown as a notice
 *     over the current screen, which stays. If the device still remembers
 *     that sale (the last SB_SALE_HISTORY requests) the amount must match,
 *     as in R1. If it does not (after a restart) the message is announced
 *     as it is: the frame is authenticated and guarantee G3 says a confirmed
 *     payment is never lost.
 *   - The Repeat key replays the last announcement in any state and is not
 *     "any key": it does not dismiss a screen.
 *   - Keys other than Repeat are ignored in REQUESTING and CHECKING, except
 *     Cancel in CHECKING, which asks the server to cancel as in SHOWING.
 *   - An alert plays a tone and its phrase without the amount, and shows a
 *     notice. It never changes the state.
 */
#ifndef SB_SALE_H
#define SB_SALE_H

#include "sb_amount.h"
#include "sb_key.h"
#include "sb_link.h"
#include "sb_types.h"
#include "sb_voice.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_SALE_REQUEST_TIMEOUT_MS 10000u /* 6.3: no answer in 10 s */
#define SB_SALE_PAID_SHOW_MS 5000u        /* 6.3: PAID for 5 s */
#define SB_SALE_CLOSED_SHOW_MS 3000u      /* 6.3: CLOSED for 3 s */
#define SB_SALE_NOTICE_SHOW_MS 8000u      /* a notice over another screen */
#define SB_SALE_VOICE_MAX_AGE_S 600u      /* protocol 6: older is tone only */
#define SB_SALE_HISTORY 16u               /* requests remembered for R1 */
#define SB_SALE_QR_MAX_DEFAULT 425u       /* longest upi string the screen can draw */

typedef enum {
    SB_SALE_IDLE = 0,
    SB_SALE_REQUESTING,
    SB_SALE_SHOWING,
    SB_SALE_CHECKING,
    SB_SALE_PAID,
    SB_SALE_CLOSED,
    SB_SALE_ERROR
} sb_sale_state_t;

/* Why the ERROR screen is up. sb_sale_error_text() gives the words. */
typedef enum {
    SB_SALE_ERR_NONE = 0,
    SB_SALE_ERR_UNREACHABLE,     /* "Server not reachable" */
    SB_SALE_ERR_REJECT_AMOUNT,   /* sale.rejected, code "amount" */
    SB_SALE_ERR_REJECT_BUSY,
    SB_SALE_ERR_REJECT_GATEWAY,
    SB_SALE_ERR_REJECT_DISABLED,
    SB_SALE_ERR_REJECT_RATE,
    SB_SALE_ERR_AMOUNT_MISMATCH, /* R1: "Amount mismatch" */
    SB_SALE_ERR_QR_TOO_LONG,     /* the upi string does not fit this screen */
    SB_SALE_ERR_BAD_REPLY,       /* the server named another sale for our request */
    SB_SALE_ERR_DEVICE           /* no random number for the reference */
} sb_sale_error_t;

/* Why the CLOSED screen is up. */
typedef enum {
    SB_SALE_END_EXPIRED = 0, /* "Not paid: expired" */
    SB_SALE_END_CANCELLED,   /* "Cancelled" */
    SB_SALE_END_FAILED,      /* "Not paid: failed" */
    SB_SALE_END_NOT_OPEN     /* "ready" listed no open sale; reason not given */
} sb_sale_end_t;

/* A line under the amount entry after a key was refused. */
typedef enum {
    SB_SALE_HINT_NONE = 0,
    SB_SALE_HINT_ENTER_AMOUNT, /* Enter on an empty line */
    SB_SALE_HINT_TOO_LOW,
    SB_SALE_HINT_TOO_HIGH,
    SB_SALE_HINT_TWO_DECIMALS
} sb_sale_hint_t;

/* What an announcement or a notice is about. */
typedef enum {
    SB_SALE_SAY_NONE = 0,
    SB_SALE_SAY_PAYMENT,        /* "Payment received" + amount */
    SB_SALE_SAY_LATE_PAYMENT,   /* "Late payment received" + amount, another tone */
    SB_SALE_SAY_ALERT_MISMATCH, /* "Amount mismatch, check with customer" */
    SB_SALE_SAY_ALERT_ORPHAN,   /* a payment that matches no sale */
    SB_SALE_SAY_MISMATCH        /* notice only: R1 broken for a sale not on screen */
} sb_sale_say_t;

typedef struct {
    sb_sale_say_t kind;
    sb_paise_t amount;
    /*
     * voice = true: play the phrase (and, when speak_amount, the amount).
     * voice = false: play only the short tone for this kind; the screen
     * shows the rest (protocol 6: a confirmation older than 600 s).
     */
    bool voice;
    bool speak_amount;   /* true only for the two payment kinds */
    sb_lang_mode_t lang; /* cfg.lang */
    bool repeat;         /* true when the Repeat key asked for it */
} sb_sale_announce_t;

/* Everything the screen needs. Strings stay valid until the next call
 * into sb_sale_*. */
typedef struct {
    sb_sale_state_t state;
    bool online; /* false: show "Reconnecting..." */

    /* IDLE */
    char entry[SB_AMOUNT_ENTRY_TEXT_SIZE]; /* as typed, Indian grouping */
    sb_sale_hint_t hint;
    sb_paise_t min;
    sb_paise_t max;

    /* REQUESTING, SHOWING, CHECKING, PAID, CLOSED, and some errors */
    sb_paise_t amount;
    char amount_text[SB_AMOUNT_FORMAT_SIZE]; /* "1,25,000.50" */
    const char *payee;                       /* shop name from cfg */

    /* SHOWING */
    const char *upi; /* draw exactly upi_len bytes as the QR */
    size_t upi_len;
    uint32_t seconds_left;
    bool cancelling; /* Cancel was pressed; waiting for the server */

    bool late;             /* PAID: a late payment */
    sb_sale_end_t end;     /* CLOSED */
    sb_sale_error_t error; /* ERROR */

    /* A notice over whatever is showing; SB_SALE_SAY_NONE when there is none. */
    sb_sale_say_t notice;
    sb_paise_t notice_amount;
    char notice_amount_text[SB_AMOUNT_FORMAT_SIZE];
} sb_sale_view_t;

typedef struct {
    void *ctx;
    /* Cryptographic random bytes for the sale reference. */
    bool (*random)(void *ctx, uint8_t *out, size_t len);
    /* sb_link_send_sale_create / sb_link_send_sale_cancel. */
    bool (*send_create)(void *ctx, const char *ref, sb_paise_t amount);
    bool (*send_cancel)(void *ctx, const char *sale);
    /* Draw this. Called whenever anything on the screen changes. */
    void (*show)(void *ctx, const sb_sale_view_t *view);
    /* Say or beep this. */
    void (*announce)(void *ctx, const sb_sale_announce_t *what);
    /* The Menu key was pressed on the amount screen. May be NULL. */
    void (*menu)(void *ctx);
} sb_sale_io_t;

typedef struct {
    char ref[SB_LINK_REF_SIZE];
    sb_paise_t amount;
} sb_sale_past_t;

typedef struct {
    sb_sale_io_t io;
    sb_sale_state_t state;
    bool online;
    sb_amount_t entry;
    sb_sale_hint_t hint;

    /* From cfg. */
    char payee[SB_LINK_NAME_SIZE];
    sb_lang_mode_t lang;
    size_t qr_max;

    /* The sale being tracked (REQUESTING .. CLOSED). */
    char ref[SB_LINK_REF_SIZE];
    char sale_id[SB_LINK_SALE_ID_SIZE]; /* empty until the server names it */
    sb_paise_t amount;                  /* the amount this device asked for */
    char upi[SB_LINK_UPI_SIZE];
    size_t upi_len;
    bool create_sent; /* on the current connection */
    bool cancel_wanted;
    bool cancel_sent; /* on the current connection */
    bool late;
    sb_sale_end_t end;
    sb_sale_error_t error;

    /* A request the device gave up on: if the server opens it, cancel it. */
    char abandoned_ref[SB_LINK_REF_SIZE];

    sb_ms_t deadline;   /* REQUESTING, PAID, CLOSED */
    sb_ms_t expires_at; /* SHOWING: when the display countdown reaches zero */
    uint32_t shown_seconds;

    sb_sale_say_t notice;
    sb_paise_t notice_amount;
    sb_ms_t notice_until;

    bool has_last;
    sb_sale_announce_t last; /* for the Repeat key */

    sb_sale_past_t history[SB_SALE_HISTORY];
    uint8_t history_next;

    bool dirty;
    sb_sale_view_t view;
} sb_sale_t;

/*
 * Returns false if a required callback is missing (menu is optional).
 * qr_max_bytes is the longest upi string the screen can draw (0 means
 * SB_SALE_QR_MAX_DEFAULT). The first screen is shown at once.
 */
bool sb_sale_init(sb_sale_t *s, const sb_sale_io_t *io, size_t qr_max_bytes);

/* A key press (or a Clear auto-repeat) from the keypad. */
void sb_sale_on_key(sb_sale_t *s, sb_key_t key, sb_ms_t now);

/* A message the link delivered. Types the sale does not use are ignored. */
void sb_sale_on_message(sb_sale_t *s, const sb_link_msg_t *m, sb_ms_t now);

/* The link went down (sb_link's schedule_reconnect). */
void sb_sale_on_link_down(sb_sale_t *s, sb_ms_t now);

/* Call at least every 250 ms. */
void sb_sale_tick(sb_sale_t *s, sb_ms_t now);

sb_sale_state_t sb_sale_state(const sb_sale_t *s);
const sb_sale_view_t *sb_sale_view(const sb_sale_t *s);

/*
 * The clips to play for an announcement, in order (the voice component's
 * lists). A buffer of SB_VOICE_ANNOUNCE_MAX_CLIPS always fits.
 * *count is 0 when what->voice is false: play only the tone for the kind.
 * Returns false, with *count 0, on a NULL argument, a kind that has no
 * announcement, or a buffer that is too small: play the tone then too.
 * If the amount cannot be spoken (it never can be zero or above
 * SB_PAISE_HARD_MAX when it came through the link) the sentence is given
 * without an amount; a wrong amount is never spoken.
 */
bool sb_sale_announce_clips(const sb_sale_announce_t *what, sb_clip_id_t *out, size_t cap,
                            size_t *count);

/* The words for the screen, in English (version 1 shows English only). */
const char *sb_sale_state_text(sb_sale_state_t state);
const char *sb_sale_error_text(sb_sale_error_t error);
const char *sb_sale_end_text(sb_sale_end_t end);
const char *sb_sale_hint_text(sb_sale_hint_t hint);
const char *sb_sale_notice_text(sb_sale_say_t kind);

#define SB_SALE_TEXT_RECONNECTING "Reconnecting..."
#define SB_SALE_TEXT_SCAN "Scan & Pay with any UPI app"
#define SB_SALE_TEXT_CANCELLING "Cancelling..."

#ifdef __cplusplus
}
#endif

#endif /* SB_SALE_H */
