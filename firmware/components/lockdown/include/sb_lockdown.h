/*
 * sb_lockdown.h - a release device sells only when its protection is complete.
 *
 * The steps on the bench burn eFuses by hand, and one that was left out shows
 * nowhere: the device would work and give its keys away. So a release build
 * looks at every start. Development builds do not use this.
 */
#ifndef SB_LOCKDOWN_H
#define SB_LOCKDOWN_H

#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* As read from the chip. */
typedef struct {
    bool device_key;       /* KEY3: purpose HMAC_UP, and software cannot read it */
    bool nvs_key;          /* KEY4: the same */
    bool secure_boot;      /* on */
    bool flash_encryption; /* on, in release mode */
} sb_lockdown_t;

/* NULL when all of it is right. Otherwise the first thing that is missing, in
 * words for the screen (at most 40 characters). */
const char *sb_lockdown_missing(const sb_lockdown_t *l);

#ifdef __cplusplus
}
#endif

#endif /* SB_LOCKDOWN_H */
