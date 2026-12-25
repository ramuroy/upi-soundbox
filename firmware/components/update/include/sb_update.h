/*
 * sb_update.h - the rules of a firmware update (docs/architecture.md 6.6,
 * decision UP-023), without the download itself.
 *
 *   ota.offer -> kept, if it is another version than the one running and not
 *   one that was refused before -> installed when the shopkeeper confirms
 *   (Menu > Install update) or in the quiet hour, and only while the amount
 *   screen is empty and idle -> restart into the new slot ("on trial") ->
 *   confirmed by the first complete device-link handshake ("ready"), or
 *   rolled back after SB_UPDATE_TRIAL_MS.
 *
 * Remembered over restarts, in one piece that the caller stores:
 *   trying   the version being installed. Stored BEFORE the start slot is
 *            switched, so that no new version ever starts without a record.
 *   refused  the last version that failed for good. It is not tried again; the
 *            server must offer another one.
 *   failed   how many trials of "suspect" failed. A trial also fails when the
 *            shop's power or internet does, so one failure proves nothing: a
 *            version is refused after SB_UPDATE_TRIALS trials that had a
 *            network, or SB_UPDATE_TRIALS_MAX of any kind.
 *
 * Where the documents leave things open:
 *   - The quiet hour is 03:00 to 04:00 India time (UTC+5:30), and the device
 *     must have been idle for SB_UPDATE_IDLE_MS.
 *   - A download that fails is tried SB_UPDATE_TRIES times, an hour apart,
 *     and then reported with ok = false. The offer stays available in the
 *     menu until the link reconnects or another one arrives.
 *   - A download that the shopkeeper cancels is not a failure. It starts again
 *     only when they confirm again, or in the quiet hour.
 *   - An offer is good for the connection it came on and later ones; it is
 *     not stored. After a restart the server offers again.
 */
#ifndef SB_UPDATE_H
#define SB_UPDATE_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_UPDATE_VERSION_SIZE 33u /* 32 printable ASCII characters */
#define SB_UPDATE_URL_SIZE 513u
#define SB_UPDATE_TRIAL_MS 300000u  /* architecture 6.6: 5 minutes */
#define SB_UPDATE_RETRY_MS 3600000u /* 1 hour */
#define SB_UPDATE_TRIES 3u      /* downloads */
#define SB_UPDATE_TRIALS 3u     /* starts of the new image, with a network */
#define SB_UPDATE_TRIALS_MAX 6u /* starts, with or without */
#define SB_UPDATE_IDLE_MS 600000u /* before the quiet hour counts */
#define SB_UPDATE_QUIET_FROM_MIN 180u /* 03:00 */
#define SB_UPDATE_QUIET_TO_MIN 240u   /* 04:00 */
#define SB_UPDATE_UTC_OFFSET_S 19800u /* India: 5 h 30 min, no summer time */

typedef struct {
    char version[SB_UPDATE_VERSION_SIZE];
    char url[SB_UPDATE_URL_SIZE];
    uint8_t sha256[32];
    uint32_t size;
} sb_update_offer_t;

/* What the caller stores, as it is. All zero: nothing yet. */
typedef struct {
    char trying[SB_UPDATE_VERSION_SIZE];
    char refused[SB_UPDATE_VERSION_SIZE];
    char suspect[SB_UPDATE_VERSION_SIZE];
    uint8_t failed;         /* trials of suspect that failed, with a network */
    uint8_t failed_offline; /* and without */
    uint8_t network_seen;   /* the present trial has had a network */
} sb_update_state_t;

typedef struct {
    char running[SB_UPDATE_VERSION_SIZE];
    sb_update_state_t st; /* stored */
    uint32_t slot_size;
    bool have_offer;
    sb_update_offer_t offer;
    bool confirmed; /* the shopkeeper said yes */
    bool busy;      /* a download is running */
    uint8_t tries;
    sb_ms_t next_try;

    bool on_trial; /* this start is the first of a new image */
    sb_ms_t trial_end;

    /* A result the server has not been told yet. */
    bool have_result;
    bool result_ok;
    char result_version[SB_UPDATE_VERSION_SIZE];
    const char *result_detail;
} sb_update_t;

/*
 * At start-up. stored: what was stored last. on_trial: the bootloader says this
 * image has not been confirmed yet. rolled_back: the bootloader has marked the
 * version in stored->trying as bad (needed only when another one runs).
 * Works out what happened to an update that was being tried:
 *   running it, on trial           wait for "ready"
 *   running it, already confirmed  the result was not sent: send it again
 *   running another one            it was rolled back: count it. Or the power
 *                                  went before the switch: forget it.
 * Returns true when the state changed: store it.
 */
bool sb_update_init(sb_update_t *u, const char *running, const sb_update_state_t *stored,
                    bool on_trial, bool rolled_back, uint32_t slot_size, sb_ms_t now);

/* An ota.offer. Returns true when it is kept (show "update available"). */
bool sb_update_on_offer(sb_update_t *u, const char *version, const char *url,
                        const uint8_t sha256[32], uint32_t size);

/* The shopkeeper confirmed in the menu. */
void sb_update_confirm(sb_update_t *u);

/*
 * May the download start now? idle: the amount screen is up and empty, no
 * menu, no set-up, the link is ready. idle_since: when that began.
 * unix_time: 0 when the clock is not set.
 * When it returns true, the update counts as busy until one of the next two.
 */
bool sb_update_start_now(sb_update_t *u, bool idle, sb_ms_t idle_since, uint64_t unix_time,
                         sb_ms_t now);

/* The image is written and checked. Store the state, then switch the start slot,
 * then restart. busy stays true. */
void sb_update_on_installed(sb_update_t *u);
/* It failed, also after sb_update_on_installed (store the state then). detail
 * is a constant string of at most 64 characters. */
void sb_update_on_failed(sb_update_t *u, const char *detail, sb_ms_t now);
/* The shopkeeper stopped the download. */
void sb_update_on_cancelled(sb_update_t *u, sb_ms_t now);

/* The device has an address in the shop's network. Returns true when the state
 * changed. */
bool sb_update_on_network(sb_update_t *u);

/*
 * The link is "ready". Returns true when the running image must be
 * confirmed now (it was on trial). The caller does that, then reads the
 * result to send.
 */
bool sb_update_on_ready(sb_update_t *u);

/* True once the trial has run out: go back to the previous image. */
bool sb_update_trial_over(const sb_update_t *u, sb_ms_t now);

/* The result was sent. Returns true when the state changed. */
bool sb_update_result_sent(sb_update_t *u);

#ifdef __cplusplus
}
#endif

#endif /* SB_UPDATE_H */
