/* sb_keys.c - see sb_keys.h, and sb_keypad.h for the scan rules. */
#include "sdkconfig.h"

#include "sb_keys.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sb_board.h"
#include "sb_chord.h"
#include "sb_health.h"
#include "sb_keypad.h"
#ifdef CONFIG_SB_BUILD_QEMU
#include "driver/uart.h"
#endif

static const char *TAG = "keys";
static sb_keys_fn on_key;
static bool chord_allowed;

#ifndef CONFIG_SB_BUILD_QEMU
_Static_assert(configTICK_RATE_HZ == 1000, "the keypad needs a 1 ms tick");

static const uint8_t rows[SB_KEYPAD_ROWS] = SB_PINS_KEY_ROWS;
static const uint8_t cols[SB_KEYPAD_COLS] = SB_PINS_KEY_COLS;

static bool pins_init(void)
{
    gpio_config_t out = { .mode = GPIO_MODE_OUTPUT_OD };
    gpio_config_t in = { .mode = GPIO_MODE_INPUT };
    unsigned i;

    for (i = 0; i < SB_KEYPAD_ROWS; i++) {
        (void)gpio_set_level(rows[i], 1); /* open-drain: 1 lets go of the line */
        out.pin_bit_mask |= 1ULL << rows[i];
    }
    for (i = 0; i < SB_KEYPAD_COLS; i++) {
        in.pin_bit_mask |= 1ULL << cols[i];
    }
    return gpio_config(&out) == ESP_OK && gpio_config(&in) == ESP_OK;
}

static void task(void *arg)
{
    static sb_keypad_t kp;
    static sb_chord_t chord;
    TickType_t last = xTaskGetTickCount();
    bool was_held = false;
    uint8_t row;

    (void)arg;
    sb_health_watch();
    sb_keypad_init(&kp);
    sb_chord_init(&chord, (sb_ms_t)(esp_timer_get_time() / 1000));
    row = sb_keypad_first_row(&kp);
    (void)gpio_set_level(rows[row], 0);
    for (;;) {
        sb_keypad_event_t ev;
        uint8_t levels = 0;
        uint8_t next;
        sb_ms_t now;
        unsigned i;

        if (xTaskDelayUntil(&last, 1) == pdFALSE) {
            esp_rom_delay_us(SB_KEYPAD_SETTLE_US); /* late: the row was driven just now */
        }
        for (i = 0; i < SB_KEYPAD_COLS; i++) {
            levels |= (uint8_t)(gpio_get_level(cols[i]) << i);
        }
        now = (sb_ms_t)(esp_timer_get_time() / 1000);
        next = sb_keypad_scan(&kp, levels, now);
        (void)gpio_set_level(rows[row], 1);
        (void)gpio_set_level(rows[next], 0);
        row = next;
        while (sb_keypad_pop(&kp, &ev)) {
            switch (ev.type) {
            case SB_KEYPAD_EV_PRESS:
            case SB_KEYPAD_EV_REPEAT:
                on_key(SB_KEYS_PRESS, ev.key);
                break;
            case SB_KEYPAD_EV_STUCK:
                ESP_LOGW(TAG, "key %d is stuck", (int)ev.key);
                on_key(SB_KEYS_STUCK, ev.key);
                break;
            case SB_KEYPAD_EV_OVERFLOW:
                ESP_LOGW(TAG, "key events were lost");
                break;
            case SB_KEYPAD_EV_NONE:
            case SB_KEYPAD_EV_RELEASE:
            case SB_KEYPAD_EV_STUCK_CLEARED:
            default:
                break;
            }
        }
        if (chord_allowed &&
            sb_chord_step(&chord,
                          sb_keypad_is_down(&kp, SB_KEY_CLEAR) &&
                              sb_keypad_is_down(&kp, SB_KEY_ENTER),
                          now)) {
            if (chord.state == SB_CHORD_HELD) {
                was_held = true;
                on_key(SB_KEYS_RESET_HELD, SB_KEY_NONE);
            } else if (was_held) {
                on_key(chord.state == SB_CHORD_DONE ? SB_KEYS_RESET_NOW : SB_KEYS_RESET_OFF,
                       SB_KEY_NONE);
            }
        }
        sb_health_alive();
    }
}

bool sb_keys_init(sb_keys_fn fn, bool power_up)
{
    on_key = fn;
    chord_allowed = power_up;
    return pins_init() && xTaskCreate(task, "keypad", 3072, NULL, 12, NULL) == pdPASS;
}

#else
/* The injected key source: one character on UART0 is one key press. */
static void task(void *arg)
{
    (void)arg;
    sb_health_watch();
    for (;;) {
        uint8_t c;
        sb_key_t k = SB_KEY_NONE;

        sb_health_alive();
        if (uart_read_bytes(UART_NUM_0, &c, 1, pdMS_TO_TICKS(500)) != 1) {
            continue;
        }
        if (c >= '0' && c <= '9') {
            k = (sb_key_t)((int)SB_KEY_0 + (c - '0'));
        } else {
            switch (c) {
            case '.': k = SB_KEY_DOT; break;
            case '<': k = SB_KEY_CLEAR; break;
            case 'E': k = SB_KEY_ENTER; break;
            case 'X': k = SB_KEY_CANCEL; break;
            case 'R': k = SB_KEY_REPEAT; break;
            case 'M': k = SB_KEY_MENU; break;
            case 'F': /* the chord, held to the end */
                if (chord_allowed) {
                    on_key(SB_KEYS_RESET_HELD, SB_KEY_NONE);
                    on_key(SB_KEYS_RESET_NOW, SB_KEY_NONE);
                }
                break;
            default: break;
            }
        }
        if (k != SB_KEY_NONE) {
            ESP_LOGI(TAG, "QEMU: key '%c'", c);
            on_key(SB_KEYS_PRESS, k);
        }
    }
}

bool sb_keys_init(sb_keys_fn fn, bool power_up)
{
    on_key = fn;
    chord_allowed = power_up;
    return uart_driver_install(UART_NUM_0, 256, 0, 0, NULL, 0) == ESP_OK &&
           xTaskCreate(task, "keypad", 3072, NULL, 12, NULL) == pdPASS;
}
#endif
