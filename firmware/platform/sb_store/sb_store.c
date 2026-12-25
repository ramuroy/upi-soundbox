/* sb_store.c - see sb_store.h. */
#include "sdkconfig.h"

#include "sb_store.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#ifdef CONFIG_NVS_ENCRYPTION
#include "mbedtls/platform_util.h"
#include "nvs_sec_provider.h"
#endif

static const char *TAG = "store";

bool sb_store_init(void)
{
    esp_err_t err;

#ifdef CONFIG_NVS_ENCRYPTION
    /* nvs_flash_init() would make a key and burn it into eFuse if the block
     * is empty. That belongs to the bench: here a missing key is a fault. */
    nvs_sec_scheme_t *scheme = nvs_flash_get_default_security_scheme();
    nvs_sec_cfg_t keys;

    err = scheme == NULL ? ESP_ERR_NOT_FOUND : nvs_flash_read_security_cfg_v2(scheme, &keys);
    if (err == ESP_OK) {
        err = nvs_flash_secure_init(&keys);
    }
    mbedtls_platform_zeroize(&keys, sizeof keys);
#else
    err = nvs_flash_init();
#endif
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "storage cannot be opened: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

static bool get_str(const char *space, const char *key, char *out, size_t cap)
{
    nvs_handle_t h;
    size_t len = cap;
    esp_err_t err;

    out[0] = '\0';
    if (nvs_open(space, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    err = nvs_get_str(h, key, out, &len);
    nvs_close(h);
    if (err != ESP_OK) {
        out[0] = '\0';
        return false;
    }
    return true;
}

/* Exactly len bytes, or nothing. */
static bool get_blob(const char *space, const char *key, void *out, size_t len)
{
    nvs_handle_t h;
    size_t have = len;
    esp_err_t err;

    if (nvs_open(space, NVS_READONLY, &h) != ESP_OK) {
        memset(out, 0, len);
        return false;
    }
    err = nvs_get_blob(h, key, out, &have);
    nvs_close(h);
    if (err != ESP_OK || have != len) {
        memset(out, 0, len);
        return false;
    }
    return true;
}

static bool set_blob(const char *space, const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(space, NVS_READWRITE, &h);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s: %s", space, esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(h, key, data, len);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s/%s: not written: %s", space, key, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static bool get_u64(const char *space, const char *key, uint64_t *out)
{
    nvs_handle_t h;
    esp_err_t err;

    if (nvs_open(space, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    err = nvs_get_u64(h, key, out);
    nvs_close(h);
    return err == ESP_OK;
}

static bool set_u64(const char *space, const char *key, uint64_t value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(space, NVS_READWRITE, &h);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s: %s", space, esp_err_to_name(err));
        return false;
    }
    err = nvs_set_u64(h, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s/%s: not written: %s", space, key, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

bool sb_store_identity(char id[SB_STORE_ID_SIZE], char host[SB_STORE_HOST_SIZE])
{
    size_t i;

    if (!get_str("factory", "id", id, SB_STORE_ID_SIZE) ||
        !get_str("factory", "host", host, SB_STORE_HOST_SIZE)) {
        return false;
    }
    if (strlen(id) != SB_STORE_ID_SIZE - 1u || strspn(id, "0123456789abcdef") != strlen(id)) {
        return false;
    }
    /* host or host:port, nothing that could change the address's meaning. */
    for (i = 0; host[i] != '\0'; i++) {
        if (strchr("abcdefghijklmnopqrstuvwxyz0123456789.-:", host[i]) == NULL) {
            return false;
        }
    }
    return i > 0u;
}

#ifdef CONFIG_SB_DEV_KEY_IN_NVS
bool sb_store_dev_key(uint8_t key[32])
{
    return get_blob("factory", "kdev", key, 32);
}
#endif

bool sb_store_last_msg(uint64_t *msg)
{
    return get_u64("link", "msg", msg);
}

bool sb_store_set_last_msg(uint64_t msg)
{
    return set_u64("link", "msg", msg);
}

/* The name, then the password, each in its full field with zeros behind it.
 * tools/provision.py writes the same. */
_Static_assert(sizeof(sb_setup_form_t) == SB_SETUP_SSID_SIZE + SB_SETUP_PASS_SIZE, "no padding");

bool sb_store_wifi(sb_setup_form_t *out)
{
    return get_blob("shop", "wifi", out, sizeof *out) && out->ssid[0] != '\0' &&
           out->ssid[sizeof out->ssid - 1u] == '\0' && out->pass[sizeof out->pass - 1u] == '\0';
}

bool sb_store_set_wifi(const sb_setup_form_t *in)
{
    return set_blob("shop", "wifi", in, sizeof *in);
}

void sb_store_menu(uint8_t *volume_pct, uint8_t *lang)
{
    uint64_t v = 0;

    *volume_pct = 0;
    *lang = 0;
    if (get_u64("shop", "menu", &v)) {
        *volume_pct = (uint8_t)(v & 0xFFu);
        *lang = (uint8_t)((v >> 8) & 0xFFu);
    }
}

bool sb_store_set_menu(uint8_t volume_pct, uint8_t lang)
{
    return set_u64("shop", "menu", (uint64_t)volume_pct | ((uint64_t)lang << 8));
}

void sb_store_update(sb_update_state_t *state)
{
    (void)get_blob("ota", "state", state, sizeof *state);
}

bool sb_store_set_update(const sb_update_state_t *state)
{
    return set_blob("ota", "state", state, sizeof *state);
}

uint64_t sb_store_time_floor(void)
{
    uint64_t t = 0;

    return get_u64("clock", "floor", &t) ? t : 0u;
}

bool sb_store_set_time_floor(uint64_t unix_time)
{
    return set_u64("clock", "floor", unix_time);
}

bool sb_store_forget_shop(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("shop", NVS_READWRITE, &h);

    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "factory reset: %s", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

uint32_t sb_store_count_brownout(void)
{
    uint64_t n = 0;

    (void)get_u64("power", "brownouts", &n);
    n++;
    (void)set_u64("power", "brownouts", n);
    return n > UINT32_MAX ? UINT32_MAX : (uint32_t)n;
}

uint64_t sb_store_note(void)
{
    uint64_t note = 0;

    return get_u64("power", "sound", &note) ? note : 0u;
}

bool sb_store_set_note(uint64_t packed)
{
    return set_u64("power", "sound", packed);
}
