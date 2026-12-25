/* sb_trust.c - see sb_trust.h. */
#include "sb_trust.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "sdkconfig.h"
#include "sb_clock.h"

/* Without it esp-tls ignores sb_trust_attach, and no connection is possible. */
#ifndef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#error "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE is off: see sdkconfig.defaults, make the build folder anew"
#endif

_Static_assert(SB_CLOCK_CERT_FUTURE == MBEDTLS_X509_BADCERT_FUTURE, "the same flag");

extern const char trust_roots_pem_start[] asm("_binary_trust_roots_pem_start");

static const char *TAG = "trust";
static mbedtls_x509_crt roots; /* read once, kept */
static bool have_roots;
static sb_clock_chain_t chain; /* the TLS client's task */
static _Atomic uint64_t certificate_time;

const char *sb_trust_roots_pem(void)
{
    return trust_roots_pem_start;
}

/* mbedtls calls this once for each certificate of the chain, the server's own
 * (depth 0) last. It only looks: the flags, and so the verdict, stay as they
 * are. */
static int look(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    const mbedtls_x509_time *t = &crt->valid_from;

    (void)ctx;
    sb_clock_chain_add(&chain, *flags,
                       sb_clock_unix(t->year, t->mon, t->day, t->hour, t->min, t->sec));
    if (depth == 0) {
        atomic_store(&certificate_time, sb_clock_chain_time(&chain));
    }
    return 0;
}

esp_err_t sb_trust_attach(void *conf)
{
    memset(&chain, 0, sizeof chain);
    atomic_store(&certificate_time, 0u);
    if (!have_roots) {
        mbedtls_x509_crt_init(&roots);
        have_roots = mbedtls_x509_crt_parse(&roots, (const unsigned char *)trust_roots_pem_start,
                                            strlen(trust_roots_pem_start) + 1u) == 0;
        if (!have_roots) {
            mbedtls_x509_crt_free(&roots);
            ESP_LOGE(TAG, "the trust roots cannot be read");
            return ESP_FAIL; /* without them mbedtls refuses every server */
        }
    }
    mbedtls_ssl_conf_ca_chain(conf, &roots, NULL);
    mbedtls_ssl_conf_verify(conf, look, NULL);
    return ESP_OK;
}

uint64_t sb_trust_certificate_time(void)
{
    return atomic_load(&certificate_time);
}
