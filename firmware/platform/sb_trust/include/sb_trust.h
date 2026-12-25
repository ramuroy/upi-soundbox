/* sb_trust.h - the certificate authorities the device accepts (certs/). */
#ifndef SB_TRUST_H
#define SB_TRUST_H

/* All of them, PEM, one after another, NUL-terminated. */
const char *sb_trust_roots_pem(void);

#endif /* SB_TRUST_H */
