/* sb_ota.c - see sb_ota.h. */
#include "sdkconfig.h"

#include "sb_ota.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_efuse.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#include "sb_trust.h"

static const char *TAG = "ota";
static atomic_bool running;
static atomic_bool cancelled;
static sb_update_offer_t offer;
static sb_ota_fn report;
static SemaphoreHandle_t answered;
static atomic_bool may_switch;

#define ANSWER_MS 10000u

/* Read the whole image into the slot. NULL when all is well. */
static const char *transfer(esp_http_client_handle_t http, esp_ota_handle_t ota)
{
    static uint8_t buf[4096];
    psa_hash_operation_t sha = PSA_HASH_OPERATION_INIT;
    uint8_t got[32];
    size_t n = 0;
    uint32_t have = 0;
    uint8_t shown = 0;
    const char *error = NULL;

    if (psa_hash_setup(&sha, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        return "hash not available";
    }
    while (error == NULL && have < offer.size) {
        uint32_t left = offer.size - have;
        int k = esp_http_client_read(http, (char *)buf,
                                     (int)(left < sizeof buf ? left : sizeof buf));

        if (atomic_load(&cancelled)) {
            error = SB_OTA_CANCELLED;
        } else if (k <= 0) {
            error = "download interrupted";
        } else if (psa_hash_update(&sha, buf, (size_t)k) != PSA_SUCCESS) {
            error = "hash failed";
        } else if (esp_ota_write(ota, buf, (size_t)k) != ESP_OK) {
            error = "flash write failed, or not an image";
        } else {
            uint8_t pct;

            have += (uint32_t)k;
            pct = (uint8_t)((uint64_t)have * 100u / offer.size);
            if (pct >= shown + 5u) {
                shown = pct;
                report(SB_OTA_PROGRESS, pct, NULL);
            }
        }
    }
    if (error == NULL && (psa_hash_finish(&sha, got, sizeof got, &n) != PSA_SUCCESS ||
                          n != sizeof got || memcmp(got, offer.sha256, sizeof got) != 0)) {
        error = "SHA-256 does not match";
    }
    (void)psa_hash_abort(&sha);
    return error;
}

/* The record first, then the switch: a new version must never start without a
 * record that says so. */
static const char *switch_to(const esp_partition_t *slot)
{
    (void)xSemaphoreTake(answered, 0);
    atomic_store(&may_switch, false);
    report(SB_OTA_CHECKED, 100, NULL);
    if (xSemaphoreTake(answered, pdMS_TO_TICKS(ANSWER_MS)) != pdTRUE ||
        !atomic_load(&may_switch)) {
        return "the update could not be recorded";
    }
    return esp_ota_set_boot_partition(slot) == ESP_OK ? NULL : "slot not accepted for start";
}

static const char *install(void)
{
    const esp_http_client_config_t cfg = {
        .url = offer.url,
        .cert_pem = sb_trust_roots_pem(),
        .transport_type = HTTP_TRANSPORT_OVER_SSL, /* also refuses http:// */
        .disable_auto_redirect = true,
        .timeout_ms = 15000,
        .buffer_size = 2048,
        .keep_alive_enable = true,
    };
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    esp_http_client_handle_t http;
    esp_ota_handle_t ota = 0;
    const char *error = NULL;
    int64_t length;

    if (slot == NULL || offer.size > slot->size) {
        return "no room";
    }
    http = esp_http_client_init(&cfg);
    if (http == NULL) {
        return "bad address";
    }
    if (esp_http_client_open(http, 0) != ESP_OK) {
        esp_http_client_cleanup(http);
        return "server not reachable";
    }
    length = esp_http_client_fetch_headers(http);
    if (esp_http_client_get_status_code(http) != 200) {
        error = "server refused the download";
    } else if (length != (int64_t)offer.size) {
        error = "size does not match";
    } else if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) {
        error = "slot not writable";
    }
    if (error == NULL) {
        error = transfer(http, ota);
        if (error != NULL) {
            (void)esp_ota_abort(ota);
        } else if (esp_ota_end(ota) != ESP_OK) {
            error = "image check failed";
        }
    }
    (void)esp_http_client_close(http);
    esp_http_client_cleanup(http);
    if (error == NULL) {
        esp_app_desc_t desc;

        /* The image must be what the offer said, or its trial could never be
         * matched with the offer. */
        if (esp_ota_get_partition_description(slot, &desc) != ESP_OK ||
            strncmp(desc.version, offer.version, sizeof desc.version) != 0) {
            error = "another version than offered";
        } else {
            error = switch_to(slot);
        }
    }
    return error;
}

static void task(void *arg)
{
    const char *error;

    (void)arg;
    ESP_LOGI(TAG, "installing version %s, %u bytes", offer.version, (unsigned)offer.size);
    error = install();
    if (error != NULL) {
        ESP_LOGW(TAG, "not installed: %s", error);
    } else {
        ESP_LOGI(TAG, "installed");
    }
    atomic_store(&running, false);
    report(SB_OTA_DONE, 100, error);
    vTaskDelete(NULL);
}

bool sb_ota_start(const sb_update_offer_t *o, sb_ota_fn fn)
{
    if (atomic_exchange(&running, true)) {
        return false;
    }
    if (answered == NULL) {
        answered = xSemaphoreCreateBinary();
    }
    if (answered == NULL) {
        atomic_store(&running, false);
        return false;
    }
    offer = *o;
    report = fn;
    atomic_store(&cancelled, false);
    if (xTaskCreate(task, "ota", 8192, NULL, 3, NULL) != pdPASS) {
        atomic_store(&running, false);
        return false;
    }
    return true;
}

void sb_ota_cancel(void)
{
    atomic_store(&cancelled, true);
}

void sb_ota_go_on(bool stored)
{
    atomic_store(&may_switch, stored);
    xSemaphoreGive(answered);
}

bool sb_ota_rolled_back(const char *version)
{
    const esp_partition_t *slot = esp_ota_get_last_invalid_partition();
    esp_app_desc_t desc;

    return slot != NULL && esp_ota_get_partition_description(slot, &desc) == ESP_OK &&
           strncmp(desc.version, version, sizeof desc.version) == 0;
}

bool sb_ota_on_trial(void)
{
    esp_ota_img_states_t state;

    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

bool sb_ota_confirm(void)
{
    return esp_ota_mark_app_valid_cancel_rollback() == ESP_OK;
}

bool sb_ota_confirm_burns(void)
{
#ifdef CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK
    return esp_app_get_description()->secure_version > esp_efuse_read_secure_version();
#else
    return false;
#endif
}

void sb_ota_roll_back(void)
{
    esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();

    ESP_LOGE(TAG, "cannot go back: %s", esp_err_to_name(err));
}

uint32_t sb_ota_slot_size(void)
{
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);

    return slot != NULL ? slot->size : 0u;
}
