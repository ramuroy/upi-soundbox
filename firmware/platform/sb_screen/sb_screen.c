/* sb_screen.c - see sb_screen.h. */
#include "sdkconfig.h"

#include "sb_screen.h"

#include <stdatomic.h>
#include <stdio.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sb_health.h"
#include "sb_panel.h"

#define STRIP_ROWS 32u
#define STRIPS (SB_UI_ROWS / STRIP_ROWS)
#define STRIP_BYTES (SB_UI_COLS * STRIP_ROWS * sizeof(uint16_t))
/* Everything is sent again this often, changed or not: a panel upset by a
 * static discharge repairs its picture. */
#define REFRESH_MS 60000u

static const char *TAG = "screen";
static QueueHandle_t box; /* one place: the newest screen */
static atomic_uint_fast8_t wanted = 100;
static atomic_uint_fast8_t cap;
static atomic_bool lit;
static atomic_bool dark;
static SemaphoreHandle_t light; /* around apply() */
static bool found = true;

/* Three tasks get here. The values are read under the lock, so the last one in
 * writes the newest: a task that was held up cannot bring an old limit back. */
static void apply(void)
{
    uint8_t w;
    uint8_t c;

    if (light == NULL || !atomic_load(&lit)) {
        return; /* nothing is lit before the first picture */
    }
    (void)xSemaphoreTake(light, portMAX_DELAY);
    w = (uint8_t)atomic_load(&wanted);
    c = atomic_load(&dark) ? 0u : (uint8_t)atomic_load(&cap);
#ifndef CONFIG_SB_BUILD_QEMU
    sb_panel_backlight(w < c ? w : c);
#else
    ESP_LOGI(TAG, "QEMU: backlight %u %%", w < c ? w : c);
#endif
    (void)xSemaphoreGive(light);
}

void sb_screen_dark(void)
{
    atomic_store(&dark, true);
    apply();
}

void sb_screen_brightness(uint8_t pct)
{
    if (atomic_exchange(&wanted, pct) != pct) {
        apply();
    }
}

void sb_screen_cap(uint8_t pct)
{
    if (atomic_exchange(&cap, pct) != pct) {
        apply();
    }
}

bool sb_screen_panel_found(void)
{
    return found;
}

void sb_screen_show(const sb_ui_screen_t *s)
{
    if (box != NULL) {
        (void)xQueueOverwrite(box, s);
    }
}

#ifndef CONFIG_SB_BUILD_QEMU
static uint32_t hash_of(const uint16_t *px, size_t n)
{
    uint32_t h = 2166136261u;
    size_t i;

    for (i = 0; i < n; i++) {
        h = (h ^ px[i]) * 16777619u;
    }
    return h;
}

/* Draw s; strips that did not change are not sent. */
static void draw(const sb_ui_draw_t *d, const sb_ui_screen_t *s, uint16_t *strip, bool all)
{
    static uint32_t sent[STRIPS];
    unsigned i;

    for (i = 0; i < STRIPS; i++) {
        uint16_t y = (uint16_t)(i * STRIP_ROWS);
        uint32_t h;

        if (!sb_ui_strip(d, s, y, STRIP_ROWS, strip, SB_UI_COLS * STRIP_ROWS)) {
            continue;
        }
        h = hash_of(strip, SB_UI_COLS * STRIP_ROWS);
        if (all || h != sent[i]) {
            if (sb_panel_write(y, STRIP_ROWS, strip)) {
                sent[i] = h;
            } else {
                ESP_LOGE(TAG, "a strip was not sent");
            }
        }
    }
}
#else
static void log_screen(const sb_ui_screen_t *s)
{
    char line[SB_UI_MAX_LINES * 44u];
    size_t n = 0;
    unsigned i;

    line[0] = '\0';
    for (i = 0; i < s->line_count && n < sizeof line; i++) {
        int k = snprintf(line + n, sizeof line - n, "%s%s", i > 0u ? " | " : "", s->line[i].text);

        n += k > 0 ? (size_t)k : 0u;
    }
    ESP_LOGI(TAG, "QEMU: %s%s", s->qr_len > 0u ? "[QR] " : "", line);
    if (s->qr_len > 0u) {
        ESP_LOGI(TAG, "QEMU: QR %.*s", (int)s->qr_len, s->qr);
    }
}
#endif

static void task(void *arg)
{
    static sb_ui_screen_t s;
    static sb_ui_draw_t d;
    bool have = false;
    TickType_t last_full = 0;
#ifndef CONFIG_SB_BUILD_QEMU
    uint16_t *strip = arg;
#else
    (void)arg;
#endif

    sb_health_watch();
    for (;;) {
        bool fresh = xQueueReceive(box, &s, pdMS_TO_TICKS(1000)) == pdTRUE;
        bool all = !have || xTaskGetTickCount() - last_full >= pdMS_TO_TICKS(REFRESH_MS);

        sb_health_alive();
        have = have || fresh;
        if (!have || (!fresh && !all)) {
            continue;
        }
        if (fresh && !sb_ui_begin(&d, &s)) {
            ESP_LOGE(TAG, "the QR could not be drawn");
        }
        if (all) {
            last_full = xTaskGetTickCount();
        }
#ifndef CONFIG_SB_BUILD_QEMU
        draw(&d, &s, strip, all);
#else
        if (fresh) {
            log_screen(&s);
        }
#endif
        if (!atomic_exchange(&lit, true)) {
            apply(); /* only now: no flash of old picture memory */
        }
    }
}

bool sb_screen_init(void)
{
    void *strip = NULL;

    light = xSemaphoreCreateMutex();
    if (light == NULL) {
        return false;
    }
#ifndef CONFIG_SB_BUILD_QEMU
    strip = heap_caps_malloc(STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (strip == NULL || !sb_panel_init(STRIP_BYTES, &found)) {
        ESP_LOGE(TAG, "the panel did not start");
        found = false;
        return false;
    }
#endif
    box = xQueueCreate(1, sizeof(sb_ui_screen_t));
    return box != NULL && xTaskCreate(task, "screen", 4096, strip, 4, NULL) == pdPASS;
}
