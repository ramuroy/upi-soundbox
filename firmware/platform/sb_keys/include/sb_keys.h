/*
 * sb_keys.h - the keypad task: scans one row every millisecond and reports
 * key presses (and the repeats of a held Clear key).
 */
#ifndef SB_KEYS_H
#define SB_KEYS_H

#include "sb_key.h"
#include "sb_types.h"

typedef enum {
    SB_KEYS_PRESS = 0,  /* pressed, or Clear is still held */
    SB_KEYS_STUCK,      /* down for 10 s: a fault to show */
    SB_KEYS_RESET_HELD, /* the factory-reset chord is held: say so */
    SB_KEYS_RESET_OFF,  /* let go again */
    SB_KEYS_RESET_NOW   /* held to the end */
} sb_keys_what_t;

/* Runs in the keypad task: hand it on and return. key is SB_KEY_NONE for the
 * chord. */
typedef void (*sb_keys_fn)(sb_keys_what_t what, sb_key_t key);

/* power_up: this start came from switching on; only then the chord (Clear and
 * Enter, the two outer keys of the right-hand column) is looked for. */
bool sb_keys_init(sb_keys_fn on_key, bool power_up);

#endif /* SB_KEYS_H */
