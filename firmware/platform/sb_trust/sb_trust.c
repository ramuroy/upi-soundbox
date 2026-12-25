/* sb_trust.c - see sb_trust.h. */
#include "sb_trust.h"

extern const char trust_roots_pem_start[] asm("_binary_trust_roots_pem_start");

const char *sb_trust_roots_pem(void)
{
    return trust_roots_pem_start;
}
