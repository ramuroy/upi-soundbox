/*
 * sb_ota.h - fetches a firmware image into the unused slot (architecture
 * 6.6). When, and what follows, is decided by the update component.
 *
 * Checked before the slot is chosen for the next start: HTTPS with the
 * project's trust roots, no redirects, HTTP 200, the exact size, SHA-256 of
 * every byte, ESP-IDF's image checks, and in release builds the Secure Boot
 * signature.
 */
#ifndef SB_OTA_H
#define SB_OTA_H

#include "sb_update.h"

typedef enum {
    SB_OTA_PROGRESS = 0, /* pct downloaded so far */
    SB_OTA_CHECKED,      /* the image is in place and good. The task waits for
                          * sb_ota_go_on(): store first what is being tried */
    SB_OTA_DONE          /* error is NULL: it starts at the next restart */
} sb_ota_stage_t;

/* Runs in the update task. error: NULL, or with SB_OTA_DONE a constant text of
 * at most 64 characters. */
typedef void (*sb_ota_fn)(sb_ota_stage_t stage, uint8_t pct, const char *error);
#define SB_OTA_CANCELLED "cancelled" /* the error after sb_ota_cancel() */

/* False when one is already running. The offer is copied. */
bool sb_ota_start(const sb_update_offer_t *offer, sb_ota_fn report);
/* Give up as soon as possible; done is still reported. */
void sb_ota_cancel(void);

/* The answer to SB_OTA_CHECKED. False: it could not be stored, do not switch. */
void sb_ota_go_on(bool stored);
/* The bootloader has given up a trial of this version (it can take a second:
 * the image is checked again). */
bool sb_ota_rolled_back(const char *version);

/* The running image: is it on trial (first start after an update)? */
bool sb_ota_on_trial(void);
/* Keep it. */
bool sb_ota_confirm(void);
/* True when sb_ota_confirm() will also write an eFuse (the anti-rollback
 * counter of release builds): switch radio, sound and backlight off first
 * (board rule F4), and restart afterwards. */
bool sb_ota_confirm_burns(void);
/* Mark it bad and restart into the previous one. Returns only on failure. */
void sb_ota_roll_back(void);

uint32_t sb_ota_slot_size(void);

#endif /* SB_OTA_H */
