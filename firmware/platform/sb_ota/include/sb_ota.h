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

/* Runs in the update task. done = false: pct downloaded so far.
 * done = true: error is NULL when the image is in place and will start at
 * the next restart, or a constant text of at most 64 characters. */
typedef void (*sb_ota_fn)(bool done, uint8_t pct, const char *error);

/* False when one is already running. The offer is copied. */
bool sb_ota_start(const sb_update_offer_t *offer, sb_ota_fn report);
/* Give up as soon as possible; done is still reported. */
void sb_ota_cancel(void);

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
