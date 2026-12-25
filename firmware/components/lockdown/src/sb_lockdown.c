/* sb_lockdown.c - see sb_lockdown.h. */
#include "sb_lockdown.h"

const char *sb_lockdown_missing(const sb_lockdown_t *l)
{
    return !l->secure_boot        ? "Secure Boot is off"
           : !l->flash_encryption ? "Flash encryption is not in release mode"
           : !l->device_key       ? "The device key is not protected"
           : !l->nvs_key          ? "The storage key is not protected"
                                  : NULL;
}
