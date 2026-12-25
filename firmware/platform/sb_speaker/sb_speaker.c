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
 *
 * While a flash sector is erased, both cores wait, 50 ms and more. The buffers
 * hold 120 ms, and the driver's interrupt runs from RAM (sdkconfig.defaults),
 * so that a sound goes on through it.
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
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sb_board.h"
#include "sb_devkey.h"
#include "sb_health.h"
#include "sb_voicepack.h"

#define BLOCK 160u /* samples per write: 10 ms */
#define BLOCK_MS 10u
#define DMA_DESCRIPTORS 12u

static const char *TAG = "speaker";
static SemaphoreHandle_t go;
static sb_announce_sound_t next; /* the task's while state is BUSY */
static uint8_t next_most;
static atomic_uint_fast8_t state; /* sb_speaker_state_t */
static bool ready;
static sb_voicepack_t pack;
static char voice[33] = "none";
static atomic_uint_fast8_t volume;
static atomic_uint_fast8_t cap;
static atomic_bool quiet;   /* no sound any more, until a restart */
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
    for (i = 0; i < 100u && atomic_load(&state) == SB_SPEAKER_BUSY; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return atomic_load(&state) != SB_SPEAKER_BUSY;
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

static uint8_t lower(uint8_t a, uint8_t b)
{
    return a < b ? a : b;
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
    if (i2s_new_channel(&chan, &bus, NULL) != ESP_OK) {
        return false;
    }
    if (i2s_channel_init_std_mode(bus, &std) == ESP_OK && i2s_channel_enable(bus) == ESP_OK) {
        return true;
    }
    (void)i2s_del_channel(bus); /* free for the next try */
    return false;
}

static void amplifier_on(void)
{
    (void)gpio_set_level(SB_PIN_AMP_SD_MODE, 1); /* zeros are on the bus */
    vTaskDelay(pdMS_TO_TICKS(SB_AMP_WAKE_MS) + 1u);
}

static bool write_block(const int16_t *mono, size_t n)
{
    static int16_t both[2u * BLOCK];
    size_t done = 0;
    size_t i;

    for (i = 0; i < BLOCK; i++) {
        both[2u * i] = both[2u * i + 1u] = i < n ? mono[i] : 0;
    }
    return i2s_channel_write(bus, both, sizeof both, &done, 1000) == ESP_OK && done == sizeof both;
}
#else
/* No I2S in QEMU: the same samples are made in the same time, not sent. */
static bool bus_init(void)
{
    return true;
}

static void amplifier_on(void)
{
}

static bool write_block(const int16_t *mono, size_t n)
{
    static TickType_t last;

    (void)mono;
    (void)n;
    if (xTaskGetTickCount() - last > pdMS_TO_TICKS(BLOCK_MS)) {
        last = xTaskGetTickCount();
    }
    (void)xTaskDelayUntil(&last, pdMS_TO_TICKS(BLOCK_MS));
    return true;
}
#endif

/* Silence behind the sound, until its last sample has left the buffers. */
static bool drain(void)
{
    unsigned i;
    bool ok = true;

    for (i = 0; ok && i <= DMA_DESCRIPTORS; i++) {
        ok = write_block(NULL, 0);
        sb_health_alive();
    }
    return ok;
}

/* True when every sample has gone out. */
static bool play(sb_sound_t *s, uint8_t most)
{
    static int16_t mono[BLOCK];
    uint8_t wanted = (uint8_t)atomic_load(&volume);
    uint8_t loud = lower(most, (uint8_t)atomic_load(&cap));
    uint32_t blocks = 0;
    int peak = 0;
    size_t n = BLOCK;
    bool ok = true;

    amplifier_on();
    while (ok && n == BLOCK && !atomic_load(&quiet)) {
        uint8_t now = lower(most, (uint8_t)atomic_load(&cap));
        size_t i;

        if (now < loud) {
            /* A weaker source: what waits in the buffers is too loud for it.
             * Start again, or the amount would have a hole. */
            amplifier_off();
            ESP_LOGW(TAG, "less power: the sound starts again at %u %%", now);
            loud = now;
            sb_sound_rewind(s);
            ok = drain();
            if (ok) {
                amplifier_on();
            }
            continue;
        }
        n = sb_sound_fill(s, mono, BLOCK, sb_sound_gain_q15(wanted, loud, SB_AUDIO_CEILING_PCT));
        for (i = 0; i < n; i++) {
            int v = mono[i] < 0 ? -mono[i] : mono[i];

            peak = v > peak ? v : peak;
        }
        ok = write_block(mono, n);
        blocks++;
        sb_health_alive();
    }
    ok = ok && !atomic_load(&quiet) && drain();
    amplifier_off();
#ifdef CONFIG_SB_BUILD_QEMU
    if (ok) {
        ESP_LOGI(TAG, "QEMU: played %u ms, peak %d", (unsigned)(blocks * BLOCK_MS), peak);
    }
#endif
    return ok && !atomic_load(&quiet);
}

static void log_sound(const sb_announce_sound_t *r, unsigned clips)
{
    if (r->signal_only) {
        ESP_LOGI(TAG, "signal %d", (int)r->signal);
        return;
    }
    /* A repeat and a test never look like an announcement in the log. */
    ESP_LOGI(TAG, "%s %s, %" PRIu64 " paise, %u clips%s", r->what.repeat ? "REPEAT" : "ANNOUNCE",
             sb_sale_notice_text(r->what.repeat && r->what.speak_amount ? SB_SALE_SAY_LAST
                                                                        : r->what.kind),
             r->what.amount, clips, r->what.test ? " (TEST)" : "");
    if (clips == 0u) {
        ESP_LOGW(TAG, "no voice for this announcement: tone only");
    }
}

static void task(void *arg)
{
    static sb_sound_t s;

    (void)arg;
    sb_health_watch();
    for (;;) {
        bool heard;

        sb_health_alive();
        if (xSemaphoreTake(go, pdMS_TO_TICKS(1000)) != pdTRUE) {
            continue;
        }
        log_sound(&next, sb_announce_compose(&s, &next, &pack));
        if (lower(next_most, (uint8_t)atomic_load(&cap)) < 100u) {
            vTaskDelay(pdMS_TO_TICKS(SB_WEAK_AUDIO_DELAY_MS));
        }
        heard = play(&s, next_most);
        if (!heard) {
            ESP_LOGE(TAG, "the sound was cut short");
        }
        atomic_store(&state, heard ? SB_SPEAKER_HEARD : SB_SPEAKER_FAILED);
    }
}

bool sb_speaker_init(void)
{
    if (ready) {
        return true;
    }
    if (go == NULL) {
        find_pack();
        go = xSemaphoreCreateBinary();
    }
    if (go == NULL || !bus_init()) {
        ESP_LOGE(TAG, "I2S did not start");
        return false;
    }
    ready = xTaskCreate(task, "speaker", 4096, NULL, 10, NULL) == pdPASS;
    return ready;
}

bool sb_speaker_play(const sb_announce_sound_t *sound, uint8_t most_pct)
{
    if (atomic_load(&quiet) || atomic_load(&state) == SB_SPEAKER_BUSY || !sb_speaker_init()) {
        return false;
    }
    next = *sound;
    next_most = most_pct;
    atomic_store(&state, SB_SPEAKER_BUSY);
    xSemaphoreGive(go);
    return true;
}

sb_speaker_state_t sb_speaker_result(void)
{
    uint_fast8_t now = atomic_load(&state);

    if (now == SB_SPEAKER_HEARD || now == SB_SPEAKER_FAILED) {
        atomic_store(&state, SB_SPEAKER_IDLE); /* the task writes it only while BUSY */
    }
    return (sb_speaker_state_t)now;
}
