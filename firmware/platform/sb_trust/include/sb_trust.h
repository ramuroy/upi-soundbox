/*
 * sb_trust.h - the certificate authorities the device accepts (certs/), and
 * what a refused certificate says about the time (sb_clock.h).
 */
#ifndef SB_TRUST_H
#define SB_TRUST_H

#include <stdint.h>

#include "esp_err.h"

/* All of them, PEM, one after another, NUL-terminated. */
const char *sb_trust_roots_pem(void);

/*
 * For the crt_bundle_attach field of a TLS client, instead of cert_pem: the
 * same authorities and the same checks, and the dates of the certificates are
 * looked at as they are checked. conf is an mbedtls_ssl_config. For one
 * connection at a time: the device link.
 */
esp_err_t sb_trust_attach(void *conf);

/*
 * After a connection that used sb_trust_attach: the first day of the server's
 * certificate, when the only thing wrong was that this day has not come yet by
 * the device's clock. 0 in every other case.
 */
uint64_t sb_trust_certificate_time(void);

#endif /* SB_TRUST_H */
