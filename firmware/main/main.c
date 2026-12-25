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
    const char *detail = NULL;

    sb_speaker_mute_pin(); /* before anything else can take time */
    ESP_LOGI(TAG, "soundbox %s, last start: %s", esp_app_get_description()->version,
             sb_health_reset_text());
#ifndef CONFIG_SB_BUILD_RELEASE
    ESP_LOGW(TAG, "DEVELOPMENT BUILD: not for use in a shop");
#endif
#ifdef CONFIG_SB_BUILD_RELEASE
    sb_lockdown_t chip;

    sb_devkey_lockdown(&chip);
    detail = sb_lockdown_missing(&chip);
#endif
    if (detail != NULL) {
        fault = APP_FAULT_OPEN; /* before the storage is opened */
    } else if (!sb_store_init()) {
        fault = APP_FAULT_STORAGE;
    } else if (sb_devkey_init() == SB_DEVKEY_NONE) {
        fault = APP_FAULT_KEY;
    }
    if (!app_start(fault, detail)) {
        sb_health_restart("the application did not start");
    }
}
