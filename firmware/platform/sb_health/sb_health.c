/* sb_health.c - see sb_health.h. */
#include "sdkconfig.h"

#if !defined(CONFIG_BOOTLOADER_WDT_ENABLE) || !defined(CONFIG_BOOTLOADER_WDT_DISABLE_IN_USER_CODE) || \
    !defined(CONFIG_ESP_INT_WDT) || !defined(CONFIG_ESP_TASK_WDT_INIT) || \
    !defined(CONFIG_ESP_TASK_WDT_PANIC)
#error "Decision UP-009: every watchdog stays on. Check sdkconfig.defaults."
#endif

#include "sb_health.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/wdt_hal.h"

static const char *TAG = "health";
static bool low_voltage;

void sb_health_watch(void)
{
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
}

void sb_health_alive(void)
{
    (void)esp_task_wdt_reset();
}

void sb_health_feed(void)
{
    wdt_hal_context_t rtc = RWDT_HAL_CONTEXT_DEFAULT();

    wdt_hal_write_protect_disable(&rtc);
    wdt_hal_feed(&rtc);
    wdt_hal_write_protect_enable(&rtc);
}

sb_link_reset_t sb_health_reset_reason(void)
{
    if (low_voltage) {
        return SB_LINK_RESET_BROWNOUT;
    }
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return SB_LINK_RESET_POWERON;
    case ESP_RST_SW: return SB_LINK_RESET_SOFTWARE;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return SB_LINK_RESET_WATCHDOG;
    case ESP_RST_BROWNOUT: return SB_LINK_RESET_BROWNOUT;
    case ESP_RST_PANIC: return SB_LINK_RESET_PANIC;
    default: return SB_LINK_RESET_OTHER;
    }
}

void sb_health_low_voltage(void)
{
    low_voltage = true;
}

const char *sb_health_reset_text(void)
{
    static const char *const words[] = { "power on", "restart", "watchdog",
                                         "low voltage", "crash", "other" };

    return words[(unsigned)sb_health_reset_reason() % (sizeof words / sizeof words[0])];
}

void sb_health_log(void)
{
#ifdef CONFIG_FREERTOS_USE_TRACE_FACILITY
    static TaskStatus_t t[32];
    UBaseType_t n = uxTaskGetSystemState(t, sizeof t / sizeof t[0], NULL);
    UBaseType_t i;

    ESP_LOGI(TAG, "heap: %u bytes free, %u at the lowest, largest block %u",
             (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT));
    for (i = 0; i < n; i++) {
        ESP_LOGI(TAG, "stack: %s, %u bytes never used", t[i].pcTaskName,
                 (unsigned)t[i].usStackHighWaterMark);
    }
#endif
}

void sb_health_restart(const char *why)
{
    ESP_LOGW(TAG, "restarting: %s", why);
    vTaskDelay(pdMS_TO_TICKS(50)); /* let the line out */
    esp_restart();
}
