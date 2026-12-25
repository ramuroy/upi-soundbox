/*
 * sb_speaker.c - see sb_speaker.h.
 *
 * The amplifier's rules (MAX98357A datasheet revision 16, and the digital
 * review of the board):
 *   - BCLK and LRCLK start together and never stop while SD_MODE is high:
 *     without LRCLK the output can sit at a large DC level. Here the bus is
 *     started once and then runs for ever; the driver sends zeros when there
 *     is nothing to play.
 *   - SD_MODE is high only while a sound plays, after silence is already on
 *     the bus, and goes low before anything about the bus could change.
 *   - 16 kHz, 16 bits, two slots: BCLK 512 kHz. (256 kHz is not supported.)
 *     SD_MODE high selects the left slot; the sample is put in both.
 */
#include "sdkconfig.h"

#include "sb_speaker.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sb_board.h"
#include "sb_devkey.h"
#include "sb_health.h"
#include "sb_voicepack.h"

#define BLOCK 160u /* samples per write: 10 ms */
#define DMA_DESCRIPTORS 4u
#define CLIP_GAP_MS 40u

typedef struct {
    bool signal_only;
    sb_sound_signal_t signal;
    sb_sale_announce_t what;
} request_t;

static const char *TAG = "speaker";
static QueueHandle_t requests;
static sb_voicepack_t pack;
static char voice[33] = "none";
static atomic_uint_fast8_t volume;
static atomic_uint_fast8_t cap;
static atomic_bool quiet;   /* no sound any more, until a restart */
static atomic_bool playing;
#ifndef CONFIG_SB_BUILD_QEMU
static i2s_chan_handle_t bus;
#endif

/* Also before a restart: the I2S clocks stop there. */
static void amplifier_off(void)
{
    (void)gpio_set_level(SB_PIN_AMP_SD_MODE, 0);
}

void sb_speaker_mute_pin(void)
{
    const gpio_config_t pin = {
        .pin_bit_mask = 1ULL << SB_PIN_AMP_SD_MODE,
        .mode = GPIO_MODE_OUTPUT,
    };

    amplifier_off(); /* the level first, then the output */
    (void)gpio_config(&pin);
    (void)esp_register_shutdown_handler(amplifier_off);
}

bool sb_speaker_quiet(void)
{
    unsigned i;

    atomic_store(&quiet, true);
    for (i = 0; i < 100u && atomic_load(&playing); i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return !atomic_load(&playing);
}

void sb_speaker_volume(uint8_t pct)
{
    atomic_store(&volume, pct);
}

void sb_speaker_cap(uint8_t pct)
{
    atomic_store(&cap, pct);
}

const char *sb_speaker_voice(void)
{
    return voice;
}

/* Of two good packs, the one with the higher version. */
static void find_pack(void)
{
    int sub;

    for (sub = 0x40; sub <= 0x41; sub++) {
        const esp_partition_t *p =
            esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)sub, NULL);
        esp_partition_mmap_handle_t map;
        const void *at;
        sb_voicepack_t found;
        sb_voicepack_status_t st;

        sb_health_feed();
        if (p == NULL ||
            esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &at, &map) != ESP_OK) {
            ESP_LOGE(TAG, "voice slot 0x%x cannot be read", (unsigned)sub);
            continue;
        }
        st = sb_voicepack_open(&found, at, p->size, sb_devkey_sha256, NULL);
        ESP_LOGI(TAG, "%s: %s (%d), version %" PRIu32, p->label,
                 st == SB_VOICEPACK_OK      ? "good"
                 : st == SB_VOICEPACK_ERR_MAGIC ? "empty"
                                            : "damaged",
                 (int)st, found.pack_version);
        if (st == SB_VOICEPACK_OK &&
            (pack.base == NULL || found.pack_version > pack.pack_version)) {
            pack = found;
        }
        /* The map stays: the pack in use points into it. */
    }
    if (pack.base != NULL) {
        (void)snprintf(voice, sizeof voice, "%s%" PRIu32,
                       sb_voicepack_is_placeholder(&pack) ? "placeholder-" : "", pack.pack_version);
    }
}

static sb_sound_signal_t signal_of(sb_sale_say_t kind)
{
    switch (kind) {
    case SB_SALE_SAY_PAYMENT: return SB_SOUND_PAID;
    case SB_SALE_SAY_LATE_PAYMENT: return SB_SOUND_LATE;
    case SB_SALE_SAY_ALERT_MISMATCH:
    case SB_SALE_SAY_ALERT_ORPHAN:
    case SB_SALE_SAY_MISMATCH: return SB_SOUND_ALERT;
    case SB_SALE_SAY_NONE:
    default: return SB_SOUND_NOTICE;
    }
}

/* The tone for the kind, then the words if the pack has every one of them:
 * a sentence with a missing number would be a wrong amount. */
static unsigned compose(sb_sound_t *s, const request_t *r)
{
    static sb_clip_id_t ids[SB_VOICE_ANNOUNCE_MAX_CLIPS];
    size_t n = 0;
    size_t i;

    sb_sound_clear(s);
    (void)sb_sound_add_signal(s, r->signal_only ? r->signal : signal_of(r->what.kind));
    if (r->signal_only || !sb_sale_announce_clips(&r->what, ids, SB_VOICE_ANNOUNCE_MAX_CLIPS, &n) ||
        n == 0u) {
        return 0;
    }
    if (pack.base == NULL || !sb_voicepack_has_all(&pack, ids, n)) {
        ESP_LOGW(TAG, "no voice for this announcement: tone only");
        return 0;
    }
    for (i = 0; i < n; i++) {
        const uint8_t *pcm;
        uint32_t bytes;

        (void)sb_voicepack_find(&pack, ids[i], &pcm, &bytes);
        if ((i > 0u && !sb_sound_add_gap(s, CLIP_GAP_MS)) || !sb_sound_add_clip(s, pcm, bytes)) {
            ESP_LOGE(TAG, "the announcement is too long");
            sb_sound_clear(s);
            (void)sb_sound_add_signal(s, signal_of(r->what.kind));
            return 0;
        }
    }
    return (unsigned)n;
}

static int32_t gain(void)
{
    return sb_sound_gain_q15((uint8_t)atomic_load(&volume), (uint8_t)atomic_load(&cap),
                             SB_AUDIO_CEILING_PCT);
}

#ifndef CONFIG_SB_BUILD_QEMU
static bool bus_init(void)
{
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SB_SOUND_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = SB_PIN_I2S_BCLK,
            .ws = SB_PIN_I2S_LRCLK,
            .dout = SB_PIN_I2S_DOUT,
            .din = I2S_GPIO_UNUSED,
        },
    };

    chan.dma_desc_num = DMA_DESCRIPTORS;
    chan.dma_frame_num = BLOCK;
    chan.auto_clear = true; /* zeros when there is nothing to send */
    return i2s_new_channel(&chan, &bus, NULL) == ESP_OK &&
           i2s_channel_init_std_mode(bus, &std) == ESP_OK && i2s_channel_enable(bus) == ESP_OK;
}

static void write_block(const int16_t *mono, size_t n)
{
    static int16_t both[2u * BLOCK];
    size_t done;
    size_t i;

    for (i = 0; i < BLOCK; i++) {
        both[2u * i] = both[2u * i + 1u] = i < n ? mono[i] : 0;
    }
    (void)i2s_channel_write(bus, both, sizeof both, &done, 1000);
}

static void play(sb_sound_t *s)
{
    static int16_t mono[BLOCK];
    size_t n;
    unsigned i;

    (void)gpio_set_level(SB_PIN_AMP_SD_MODE, 1); /* zeros are on the bus */
    vTaskDelay(pdMS_TO_TICKS(SB_AMP_WAKE_MS) + 1u);
    do {
        n = sb_sound_fill(s, mono, BLOCK, gain());
        write_block(mono, n);
        sb_health_alive();
    } while (n == BLOCK && !atomic_load(&quiet));
    /* Push the last sound out of the DMA buffers with silence. */
    for (i = 0; i <= DMA_DESCRIPTORS; i++) {
        write_block(mono, 0);
    }
    amplifier_off();
}
#else
/* No I2S in QEMU: the same samples are made and counted, not sent. */
static void play(sb_sound_t *s)
{
    static int16_t mono[BLOCK];
    uint32_t total = 0;
    int peak = 0;
    size_t n;

    do {
        size_t i;

        n = sb_sound_fill(s, mono, BLOCK, gain());
        for (i = 0; i < n; i++) {
            int v = mono[i] < 0 ? -mono[i] : mono[i];

            peak = v > peak ? v : peak;
        }
        total += (uint32_t)n;
        sb_health_alive();
    } while (n == BLOCK);
    ESP_LOGI(TAG, "QEMU: played %" PRIu32 " ms, peak %d", total / (SB_SOUND_RATE / 1000u), peak);
}
#endif

static void task(void *arg)
{
    static request_t r;
    static sb_sound_t s;

    (void)arg;
    sb_health_watch();
    for (;;) {
        sb_health_alive();
        if (xQueueReceive(requests, &r, pdMS_TO_TICKS(1000)) == pdTRUE) {
            unsigned clips = compose(&s, &r);

            if (r.signal_only) {
                ESP_LOGI(TAG, "signal %d", (int)r.signal);
            } else {
                ESP_LOGI(TAG, "ANNOUNCE %s, %" PRIu64 " paise, %u clips%s",
                         sb_sale_notice_text(r.what.kind), r.what.amount, clips,
                         r.what.repeat ? " (repeat)" : "");
            }
            if (atomic_load(&cap) < 100u) {
                vTaskDelay(pdMS_TO_TICKS(SB_WEAK_AUDIO_DELAY_MS));
            }
            atomic_store(&playing, true);
            if (!atomic_load(&quiet)) {
                play(&s);
            }
            atomic_store(&playing, false);
        }
    }
}

bool sb_speaker_init(void)
{
    find_pack();
    requests = xQueueCreate(12, sizeof(request_t));
#ifndef CONFIG_SB_BUILD_QEMU
    if (!bus_init()) {
        ESP_LOGE(TAG, "I2S did not start");
        return false;
    }
#endif
    return requests != NULL && xTaskCreate(task, "speaker", 4096, NULL, 10, NULL) == pdPASS;
}

bool sb_speaker_announce(const sb_sale_announce_t *what)
{
    const request_t r = { .signal_only = false, .what = *what };

    return requests != NULL && xQueueSend(requests, &r, 0) == pdTRUE;
}

bool sb_speaker_signal(sb_sound_signal_t signal)
{
    const request_t r = { .signal_only = true, .signal = signal };

    return requests != NULL && xQueueSend(requests, &r, 0) == pdTRUE;
}
