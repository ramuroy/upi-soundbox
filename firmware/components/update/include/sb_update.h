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
 * Remembered over restarts, as two short strings the caller stores:
 *   trying   the version being installed. Written BEFORE the restart.
 *   refused  the last version that failed. It is not tried again; the server
 *            must offer another one.
 *
 * Where the documents leave things open:
 *   - The quiet hour is 03:00 to 04:00 India time (UTC+5:30), and the device
 *     must have been idle for SB_UPDATE_IDLE_MS.
 *   - A download that fails is tried SB_UPDATE_TRIES times, an hour apart,
 *     and then reported with ok = false. The offer stays available in the
 *     menu until the link reconnects or another one arrives.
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
#define SB_UPDATE_TRIES 3u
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

typedef struct {
    char running[SB_UPDATE_VERSION_SIZE];
    char trying[SB_UPDATE_VERSION_SIZE];  /* stored */
    char refused[SB_UPDATE_VERSION_SIZE]; /* stored */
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
 * At start-up. trying and refused are the stored strings ("" when none);
 * on_trial: the bootloader says this image has not been confirmed yet.
 * Works out what happened to an update that was being tried:
 *   running it, on trial          wait for "ready"
 *   running it, already confirmed the result was not sent: send it again
 *   running another one           it was rolled back, or never started
 * Returns true when the stored strings changed: store both.
 */
bool sb_update_init(sb_update_t *u, const char *running, const char *trying, const char *refused,
                    bool on_trial, uint32_t slot_size, sb_ms_t now);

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

/* The image is written and checked. Store trying, then restart. */
void sb_update_on_installed(sb_update_t *u);
/* It failed; detail is a constant string of at most 64 characters. */
void sb_update_on_failed(sb_update_t *u, const char *detail, sb_ms_t now);

/*
 * The link is "ready". Returns true when the running image must be
 * confirmed now (it was on trial). The caller does that, then reads the
 * result to send.
 */
bool sb_update_on_ready(sb_update_t *u);

/* True once the trial has run out: go back to the previous image. */
bool sb_update_trial_over(const sb_update_t *u, sb_ms_t now);

/* The result was sent. Returns true when the stored strings changed. */
bool sb_update_result_sent(sb_update_t *u);

#ifdef __cplusplus
}
#endif

#endif /* SB_UPDATE_H */
