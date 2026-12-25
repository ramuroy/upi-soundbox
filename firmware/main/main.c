/*
 * main.c - start-up. See README.md for the tasks this leaves running.
 */
#include "sdkconfig.h"

#include "app.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "sb_devkey.h"
#include "sb_health.h"
#include "sb_speaker.h"
#include "sb_store.h"

static const char *TAG = "main";

void app_main(void)
{
    app_fault_t fault = APP_OK;

    sb_speaker_mute_pin(); /* before anything else can take time */
    ESP_LOGI(TAG, "soundbox %s, last start: %s", esp_app_get_description()->version,
             sb_health_reset_text());
#ifndef CONFIG_SB_BUILD_RELEASE
    ESP_LOGW(TAG, "DEVELOPMENT BUILD: not for use in a shop");
#endif
    if (!sb_store_init()) {
        fault = APP_FAULT_STORAGE;
    } else if (sb_devkey_init() == SB_DEVKEY_NONE) {
        fault = APP_FAULT_KEY;
    }
    if (fault != APP_FAULT_STORAGE && sb_health_reset_reason() == SB_LINK_RESET_BROWNOUT) {
        ESP_LOGW(TAG, "restart by low voltage, number %u", (unsigned)sb_store_count_brownout());
    }
    if (!app_start(fault)) {
        sb_health_restart("the application did not start");
    }
}
