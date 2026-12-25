/* sb_devkey.c - see sb_devkey.h. */
#include "sdkconfig.h"

#if defined(CONFIG_SB_BUILD_RELEASE) && defined(CONFIG_SB_DEV_KEY_IN_NVS)
#error "A release build must not accept a device key from NVS."
#endif

#include "sb_devkey.h"

#include "esp_efuse.h"
#include "esp_flash_encrypt.h"
#include "esp_hmac.h"
#include "esp_log.h"
#include "esp_secure_boot.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"
#include "sb_board.h"
#include "sb_store.h"

static const char *TAG = "devkey";
static sb_devkey_source_t source;

static bool sealed(unsigned key)
{
    const esp_efuse_block_t block = (esp_efuse_block_t)(EFUSE_BLK_KEY0 + key);

    return esp_efuse_get_key_purpose(block) == ESP_EFUSE_KEY_PURPOSE_HMAC_UP &&
           esp_efuse_get_key_dis_read(block);
}

void sb_devkey_lockdown(sb_lockdown_t *out)
{
    out->device_key = sealed(SB_EFUSE_KEY_DEVICE);
    out->nvs_key = sealed(SB_EFUSE_KEY_NVS);
    out->secure_boot = esp_secure_boot_enabled();
    out->flash_encryption = esp_efuse_is_flash_encryption_enabled() &&
                            esp_get_flash_encryption_mode() == ESP_FLASH_ENC_MODE_RELEASE;
}

sb_devkey_source_t sb_devkey_init(void)
{
    const esp_efuse_block_t block = (esp_efuse_block_t)(EFUSE_BLK_KEY0 + SB_EFUSE_KEY_DEVICE);

    source = SB_DEVKEY_NONE;
    if (esp_efuse_get_key_purpose(block) == ESP_EFUSE_KEY_PURPOSE_HMAC_UP) {
        if (esp_efuse_get_key_dis_read(block)) {
            source = SB_DEVKEY_EFUSE;
            return source;
        }
        /* Readable by software: not the protection it is taken for. */
        ESP_LOGE(TAG, "the device key's eFuse block is not read-protected");
#ifdef CONFIG_SB_BUILD_RELEASE
        return source;
#endif
    }
#ifdef CONFIG_SB_DEV_KEY_IN_NVS
    uint8_t key[32];

    if (sb_store_dev_key(key)) {
        source = SB_DEVKEY_UNPROTECTED;
        ESP_LOGW(TAG, "DEVELOPMENT: the device key is in NVS, not protected");
    }
    mbedtls_platform_zeroize(key, sizeof key);
#endif
    return source;
}

bool sb_devkey_hmac_ram(const uint8_t key[32], const uint8_t *head, size_t head_len,
                        const uint8_t *body, size_t body_len, uint8_t out[32])
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT; /* volatile: in RAM only */
    psa_mac_operation_t mac = PSA_MAC_OPERATION_INIT;
    psa_key_id_t id = PSA_KEY_ID_NULL;
    size_t n = 0;
    bool ok;

    psa_set_key_type(&attr, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    if (psa_import_key(&attr, key, 32, &id) != PSA_SUCCESS) {
        return false;
    }
    ok = psa_mac_sign_setup(&mac, id, PSA_ALG_HMAC(PSA_ALG_SHA_256)) == PSA_SUCCESS &&
         (head_len == 0u || psa_mac_update(&mac, head, head_len) == PSA_SUCCESS) &&
         (body_len == 0u || psa_mac_update(&mac, body, body_len) == PSA_SUCCESS) &&
         psa_mac_sign_finish(&mac, out, 32, &n) == PSA_SUCCESS && n == 32u;
    (void)psa_mac_abort(&mac);
    (void)psa_destroy_key(id); /* wipes the copy */
    return ok;
}

bool sb_devkey_hmac(const uint8_t *msg, size_t len, uint8_t out[32])
{
    switch (source) {
    case SB_DEVKEY_EFUSE:
        return esp_hmac_calculate((hmac_key_id_t)SB_EFUSE_KEY_DEVICE, msg, len, out) == ESP_OK;
#ifdef CONFIG_SB_DEV_KEY_IN_NVS
    case SB_DEVKEY_UNPROTECTED: {
        uint8_t key[32];
        bool ok = sb_store_dev_key(key) && sb_devkey_hmac_ram(key, msg, len, NULL, 0, out);

        mbedtls_platform_zeroize(key, sizeof key);
        return ok;
    }
#endif
    case SB_DEVKEY_NONE:
    default:
        return false;
    }
}

bool sb_devkey_sha256(void *ctx, const uint8_t *data, size_t len, uint8_t out[32])
{
    size_t n = 0;

    (void)ctx;
    return psa_hash_compute(PSA_ALG_SHA_256, data, len, out, 32, &n) == PSA_SUCCESS && n == 32u;
}
