/*
 * sb_store.h - what the device remembers over a restart (NVS).
 *
 *   namespace  keys                    written by
 *   factory    id, host, kdev          the bench (tools/provision.py). kdev
 *                                      exists on development boards only.
 *   shop       wifi, menu              set-up and menu
 *   link       msg                     the last reliable message handled
 *   ota        state                   sb_update
 *   clock      floor                   the latest time the backend gave
 *   power      brownouts               restarts by low voltage
 *              sound                   the note of the announce component
 *
 * Every nvs_set_...() of this ESP-IDF writes at once; nvs_commit() does
 * nothing. So what belongs together is one value: a power cut leaves the old
 * one or the new one.
 *
 * The partition is never erased by the firmware, not even when it cannot be
 * read: that would forget the device's identity and the message number that
 * keeps a payment from being announced twice.
 */
#ifndef SB_STORE_H
#define SB_STORE_H

#include "sb_setup.h"
#include "sb_types.h"
#include "sb_update.h"

#define SB_STORE_ID_SIZE 17u
#define SB_STORE_HOST_SIZE 129u

/* Open the partition; in release builds with the encryption key from eFuse.
 * False: show a fault, the device cannot work. */
bool sb_store_init(void);

/* False when the device was never provisioned, or the values are not usable. */
bool sb_store_identity(char id[SB_STORE_ID_SIZE], char host[SB_STORE_HOST_SIZE]);

#ifdef CONFIG_SB_DEV_KEY_IN_NVS
/* The unprotected device key of a development board. Wipe it after use. */
bool sb_store_dev_key(uint8_t key[32]);
#endif

/* False when none was ever stored. Setting returns true only when the number
 * is written and committed to flash. */
bool sb_store_last_msg(uint64_t *msg);
bool sb_store_set_last_msg(uint64_t msg);

bool sb_store_wifi(sb_setup_form_t *out);
bool sb_store_set_wifi(const sb_setup_form_t *in);

/* Values out of range are the reader's business (sb_menu_init). */
void sb_store_menu(uint8_t *volume_pct, uint8_t *lang);
bool sb_store_set_menu(uint8_t volume_pct, uint8_t lang);

/* All zero when nothing was stored. */
void sb_store_update(sb_update_state_t *state);
bool sb_store_set_update(const sb_update_state_t *state);

/* Factory reset: forgets the "shop" values and nothing else. The identity,
 * the last message (or old payments would be announced again), the state of an
 * update and the time stay. */
bool sb_store_forget_shop(void);

/* One more restart by low voltage; returns how many there have been. */
uint32_t sb_store_count_brownout(void);

/* The note "a sound is playing" (sb_announce.h); 0 when there is none. */
uint64_t sb_store_note(void);
bool sb_store_set_note(uint64_t packed);

uint64_t sb_store_time_floor(void);
bool sb_store_set_time_floor(uint64_t unix_time);

#endif /* SB_STORE_H */
