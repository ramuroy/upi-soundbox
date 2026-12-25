/* sb_source.c - see sb_source.h. */
#include "sdkconfig.h"

#include "sb_source.h"

#include <stdatomic.h>

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sb_board.h"
#include "sb_health.h"
#include "sb_net.h"
#include "sb_screen.h"
#include "sb_speaker.h"

#define AVERAGE 4 /* conversions per reading */
#define FIRST_REPORT_MS 3000u

static const char *TAG = "source";
static sb_source_fn on_change;
static atomic_bool careful; /* wanted */
static bool lower;          /* applied. Set at the start, then the task's */

static void apply(const sb_power_policy_t *p)
{
    uint8_t light = p->backlight_max_pct;
    uint8_t loud = p->volume_max_pct;

    if (lower) {
        light = light < SB_BROWNOUT_BACKLIGHT_PCT ? light : SB_BROWNOUT_BACKLIGHT_PCT;
        loud = loud < SB_BROWNOUT_VOLUME_PCT ? loud : SB_BROWNOUT_VOLUME_PCT;
    }
    /* The loads that act at once first; the radio's setting takes a trip
     * through the Wi-Fi task. */
    sb_speaker_cap(loud);
    sb_screen_cap(light);
    sb_net_limit_power(p->limited || lower);
}

#ifndef CONFIG_SB_BUILD_QEMU
static adc_oneshot_unit_handle_t adc;
static adc_cali_handle_t cali[2];
static const adc_channel_t channel[2] = { (adc_channel_t)SB_CC1_ADC_CHANNEL,
                                          (adc_channel_t)SB_CC2_ADC_CHANNEL };

static bool adc_init(void)
{
    const adc_oneshot_unit_init_cfg_t unit = { .unit_id = ADC_UNIT_1 };
    /* 2.5 dB: 0 to 1.1 V, enough for half of 2.04 V. */
    const adc_oneshot_chan_cfg_t cfg = { .atten = ADC_ATTEN_DB_2_5, .bitwidth = ADC_BITWIDTH_12 };
    int i;

    if (adc_oneshot_new_unit(&unit, &adc) != ESP_OK) {
        return false;
    }
    for (i = 0; i < 2; i++) {
        const adc_cali_curve_fitting_config_t c = {
            .unit_id = ADC_UNIT_1,
            .chan = channel[i],
            .atten = ADC_ATTEN_DB_2_5,
            .bitwidth = ADC_BITWIDTH_12,
        };

        if (adc_oneshot_config_channel(adc, channel[i], &cfg) != ESP_OK ||
            adc_cali_create_scheme_curve_fitting(&c, &cali[i]) != ESP_OK) {
            return false;
        }
    }
    return true;
}

/* Millivolts at the CC pin of the connector, the divider undone. */
static bool read_cc(int i, uint32_t *cc_mv)
{
    int sum = 0;
    int mv;
    int n;

    for (n = 0; n < AVERAGE; n++) {
        int raw;

        if (adc_oneshot_read(adc, channel[i], &raw) != ESP_OK) {
            return false;
        }
        sum += raw;
    }
    if (adc_cali_raw_to_voltage(cali[i], (sum + AVERAGE / 2) / AVERAGE, &mv) != ESP_OK) {
        return false;
    }
    *cc_mv = sb_power_cc_from_sense(mv <= 0 ? 0u : (uint32_t)mv, SB_CC_DIVIDER_NUM,
                                    SB_CC_DIVIDER_DEN, SB_CC_DECIDE_PIN_MV,
                                    SB_CC_DEAD_BAND_PIN_MV);
    return true;
}
#else
/* No CC pins in QEMU: a 1.5 A source on CC1. */
static bool adc_init(void)
{
    return true;
}

static bool read_cc(int i, uint32_t *cc_mv)
{
    *cc_mv = i == 0 ? 930u : 0u;
    return true;
}
#endif

static void task(void *arg)
{
    static sb_power_t p;
    sb_power_cfg_t cfg;
    TickType_t last;
    sb_ms_t begin;
    bool told = false;
    bool changed = false; /* and not told yet */

    (void)arg;
    sb_health_watch();
    sb_power_cfg_default(&cfg);
    cfg.limited_backlight_pct = SB_WEAK_BACKLIGHT_PCT;
    cfg.limited_volume_pct = SB_WEAK_VOLUME_PCT;
    if (!sb_power_init(&p, &cfg)) {
        ESP_LOGE(TAG, "the limits in sb_board.h are not valid; using the defaults");
    }
    vTaskDelay(pdMS_TO_TICKS(SB_CC_SETTLE_MS));
    last = xTaskGetTickCount();
    begin = (sb_ms_t)(esp_timer_get_time() / 1000);
    for (;;) {
        uint32_t cc1;
        uint32_t cc2;
        bool want = atomic_load(&careful);

        sb_health_alive();
        if (want != lower) {
            sb_power_policy_t policy;

            lower = want;
            sb_power_get_policy(&p, &policy);
            apply(&policy);
            ESP_LOGI(TAG, "careful limits %s", lower ? "on" : "off");
        }
        if (read_cc(0, &cc1) && read_cc(1, &cc2)) {
            sb_ms_t now = (sb_ms_t)(esp_timer_get_time() / 1000);
            bool fresh = sb_power_sample(&p, cc1, cc2, now);

            /* "Nothing advertised" is where it starts, so it never is a
             * change: say it once when the first decision is due. */
            fresh = fresh || (!told && now - begin > FIRST_REPORT_MS);
            if (fresh || changed) {
                sb_power_class_t cls = sb_power_class(&p);
                sb_power_policy_t policy;

                sb_power_get_policy(&p, &policy);
                if (fresh) {
                    apply(&policy);
                    ESP_LOGI(TAG, "USB source class %d (CC1 %u mV, CC2 %u mV)%s", (int)cls,
                             (unsigned)cc1, (unsigned)cc2, policy.limited ? ", limited" : "");
                    told = true;
                }
                changed = !on_change(cls, policy.warning);
            }
        } /* else: no sample. sb_power decides nothing across a gap. */
        (void)xTaskDelayUntil(&last, pdMS_TO_TICKS(cfg.sample_period_ms));
    }
}

void sb_source_careful(bool on)
{
    atomic_store(&careful, on);
}

bool sb_source_init(bool start_careful, sb_source_fn fn)
{
    const sb_power_policy_t start = { .limited = true,
                                      .backlight_max_pct = SB_WEAK_BACKLIGHT_PCT,
                                      .volume_max_pct = SB_WEAK_VOLUME_PCT };

    on_change = fn;
    atomic_store(&careful, start_careful);
    lower = start_careful;
    apply(&start); /* also stays, if the ADC fails */
    if (!adc_init()) {
        ESP_LOGE(TAG, "the ADC did not start: limited");
        return false;
    }
    return xTaskCreate(task, "source", 3072, NULL, 11, NULL) == pdPASS;
}
