/*
 * sb_devkey.h - HMAC-SHA256 for the device link.
 *
 * The device key K_dev is in an eFuse block that software cannot read; the
 * chip's HMAC peripheral computes with it. A development board may keep it in
 * NVS instead (CONFIG_SB_DEV_KEY_IN_NVS): then the key can be copied by
 * anyone who has the board, and the screen says so. That option does not
 * exist in release builds, and the build stops if someone forces it.
 */
#ifndef SB_DEVKEY_H
#define SB_DEVKEY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sb_lockdown.h"

typedef enum {
    SB_DEVKEY_NONE = 0, /* no usable key: the device cannot connect */
    SB_DEVKEY_EFUSE,
    SB_DEVKEY_UNPROTECTED /* development only: from NVS */
} sb_devkey_source_t;

/* Find the key. Call once, after sb_store_init(). */
sb_devkey_source_t sb_devkey_init(void);

/* What the eFuses say about this chip's protection. Reads only; call it before
 * sb_store_init(), which would burn a storage key that is missing. */
void sb_devkey_lockdown(sb_lockdown_t *out);

/* HMAC-SHA256(K_dev, msg). */
bool sb_devkey_hmac(const uint8_t *msg, size_t len, uint8_t out[32]);

/* HMAC-SHA256(key, head || body) under a key in RAM (the session key). */
bool sb_devkey_hmac_ram(const uint8_t key[32], const uint8_t *head, size_t head_len,
                        const uint8_t *body, size_t body_len, uint8_t out[32]);

/* SHA-256, in the form sb_voicepack wants. ctx is not used. */
bool sb_devkey_sha256(void *ctx, const uint8_t *data, size_t len, uint8_t out[32]);

#endif /* SB_DEVKEY_H */
