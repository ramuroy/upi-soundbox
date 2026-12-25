/* app.c - see app.h. */
#include "sdkconfig.h"

#include "app.h"

#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sb_announce.h"
#include "sb_board.h"
#include "sb_devkey.h"
#include "sb_health.h"
#include "sb_keys.h"
#include "sb_link.h"
#include "sb_menu.h"
#include "sb_net.h"
#include "sb_ota.h"
#include "sb_sale.h"
#include "sb_screen.h"
#include "sb_setup.h"
#include "sb_source.h"
#include "sb_speaker.h"
#include "sb_store.h"
#include "sb_ui.h"
#include "sb_update.h"
#include "sb_ws.h"
#include "wall_clock.h"

#define TICK_MS 50u          /* longest wait for an event */
#define CLOCK_WAIT_MS 5000u  /* for NTP, before connecting anyway */
#define DIM_AFTER_MS 60000u
#define DIM_PCT 30u
#define JOIN_TRIES 2u            /* set-up: a first failure can be chance */
#define DEAF_RESTART_MS 3600000u /* no backend for an hour: start afresh */
#define DEAF_QUIET_MS 600000u    /* and no key for ten minutes */
#define RESTART_WAIT_MS 15000u   /* a planned restart waits this long for a sound */
#define HEALTH_LOG_MS 60000u

typedef enum { EV_KEY, EV_WS, EV_NET, EV_SOURCE, EV_OTA } ev_type_t;

typedef struct {
    ev_type_t type;
    union {
        struct {
            sb_keys_what_t what;
            sb_key_t key;
        } key;
        sb_ws_event_t ws;
        sb_net_event_t net;
        struct {
            sb_power_class_t cls;
            const char *warning;
        } source;
        struct {
            sb_ota_stage_t stage;
            uint8_t pct;
            const char *error;
        } ota;
    } u;
} ev_t;

/* What is done at the last moment before a planned restart. */
typedef enum { LAST_NOTHING = 0, LAST_CONFIRM_UPDATE, LAST_ROLL_BACK } last_act_t;

static const char *TAG = "app";
static QueueHandle_t events;

/* Everything below belongs to the application task. */
static app_fault_t fault;
static const char *fault_detail;
static char device_id[SB_STORE_ID_SIZE];
static char host[SB_STORE_HOST_SIZE];
static sb_link_t lnk;
static sb_sale_t sale;
static sb_announce_t announce;
static sb_menu_t menu;
static sb_setup_t setup;
static sb_update_t update;
static sb_ui_screen_t screen;

static bool have_wifi; /* a network is stored */
static bool net_up;
static sb_ms_t net_up_at;
static bool link_wanted; /* start it once the clock allows */
static sb_link_down_t down_why;
static sb_setup_form_t trying_net;
static unsigned join_failures;
static sb_power_class_t source = SB_POWER_NONE;
static const char *source_warning;
static sb_key_t stuck_key;
static bool reset_held;
static uint8_t ota_pct;
static bool dark_sound;        /* the backlight is off while this sound plays */
static bool key_at_work;       /* sb_sale_on_key is running */
static const char *restart_why; /* a restart is planned */
static last_act_t restart_last;
static sb_ms_t restart_by;
static sb_ms_t last_activity;
static sb_ms_t idle_since;
static bool was_idle;
static sb_ms_t last_ready;
static sb_ms_t next_health_log;
static bool redraw;

static sb_ms_t now_ms(void)
{
    return (sb_ms_t)(esp_timer_get_time() / 1000);
}

/* ---- what the other tasks call -------------------------------------- */

static bool post(const ev_t *ev, uint32_t wait_ms)
{
    if (xQueueSend(events, ev, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
        ESP_LOGE(TAG, "event %d was lost", (int)ev->type);
        return false;
    }
    return true;
}

static void on_key(sb_keys_what_t what, sb_key_t key)
{
    const ev_t ev = { .type = EV_KEY, .u.key = { what, key } };

    (void)post(&ev, 0);
}

static bool on_ws(const sb_ws_event_t *w)
{
    const ev_t ev = { .type = EV_WS, .u.ws = *w };

    return post(&ev, 1000);
}

static void on_net(const sb_net_event_t *n)
{
    const ev_t ev = { .type = EV_NET, .u.net = *n };

    (void)post(&ev, 1000);
}

static bool on_source(sb_power_class_t cls, const char *warning)
{
    const ev_t ev = { .type = EV_SOURCE, .u.source = { cls, warning } };

    return post(&ev, 0);
}

static void on_ota(sb_ota_stage_t stage, uint8_t pct, const char *error)
{
    const ev_t ev = { .type = EV_OTA, .u.ota = { stage, pct, error } };

    if (stage == SB_OTA_PROGRESS) {
        (void)xQueueSend(events, &ev, 0); /* the next one says the same */
        return;
    }
    while (!post(&ev, 5000)) {
        /* This one must arrive, or the update would run for ever. */
    }
}

/* ---- sb_link's callbacks -------------------------------------------- */

static bool io_random(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    esp_fill_random(out, len); /* true random: the radio is on (sb_net_init) */
    return true;
}

static bool io_hmac_dev(void *ctx, const uint8_t *msg, size_t len, uint8_t out[SB_LINK_TAG_LEN])
{
    (void)ctx;
    return sb_devkey_hmac(msg, len, out);
}

static bool io_hmac_key(void *ctx, const uint8_t key[SB_LINK_KEY_LEN], const uint8_t *head,
                        size_t head_len, const uint8_t *body, size_t body_len,
                        uint8_t out[SB_LINK_TAG_LEN])
{
    (void)ctx;
    return sb_devkey_hmac_ram(key, head, head_len, body, body_len, out);
}

static bool io_store(void *ctx, uint64_t msg)
{
    (void)ctx;
    if (!sb_store_set_last_msg(msg)) {
        return false;
    }
    ESP_LOGI(TAG, "message %llu stored", (unsigned long long)msg);
    return true;
}

static void io_connect(void *ctx, uint32_t conn)
{
    (void)ctx;
    ESP_LOGI(TAG, "connection %u: connecting", (unsigned)conn);
    (void)sb_ws_connect(conn); /* if it is not even queued, sb_link times out */
}

static bool io_text(void *ctx, uint32_t conn, const char *text, size_t len)
{
    (void)ctx;
    return sb_ws_send(conn, true, text, len);
}

static bool io_binary(void *ctx, uint32_t conn, const uint8_t *data, size_t len)
{
    (void)ctx;
    return sb_ws_send(conn, false, data, len);
}

static void io_ping(void *ctx, uint32_t conn)
{
    (void)ctx;
    (void)sb_ws_ping(conn);
}

static void io_close(void *ctx, uint32_t conn, uint16_t code)
{
    (void)ctx;
    ESP_LOGI(TAG, "connection %u: closing with %u", (unsigned)conn, code);
    (void)sb_ws_close(conn, code);
}

static const char *down_text(sb_link_down_t why)
{
    switch (why) {
    case SB_LINK_DOWN_NOT_VERIFIED: return "Server not verified";
    case SB_LINK_DOWN_NOT_REGISTERED: return "Device not registered";
    case SB_LINK_DOWN_STARTING: return "Connecting...";
    default:
        /* The certificate's dates may be the reason (sb_clock.h). */
        return wall_clock_is_set() ? SB_SALE_TEXT_RECONNECTING : "Clock not set. Reconnecting...";
    }
}

static void io_down(void *ctx, sb_link_down_t why, uint32_t delay_ms)
{
    (void)ctx;
    down_why = why;
    if (why != SB_LINK_DOWN_STARTING) {
        ESP_LOGW(TAG, "link down (reason %d), next try in %u ms", (int)why, (unsigned)delay_ms);
    }
    sb_sale_on_link_down(&sale, now_ms());
    if (why == SB_LINK_DOWN_NOT_REGISTERED || why == SB_LINK_DOWN_NOT_VERIFIED) {
        /* The backend can be reached; Wi-Fi set-up has done its part. */
        if (sb_setup_on_server(&setup, now_ms()) == SB_SETUP_DO_CLOSE) {
            sb_net_setup_close();
        }
    }
    redraw = true;
}

static bool io_status(void *ctx, sb_link_status_t *out)
{
    char ssid[SB_SETUP_SSID_SIZE];
    int8_t rssi;

    (void)ctx;
    sb_net_status(ssid, &rssi);
    out->up_s = (uint32_t)(esp_timer_get_time() / 1000000);
    out->rssi_dbm = rssi;
    out->heap_bytes = esp_get_minimum_free_heap_size();
    out->power = source == SB_POWER_3A0   ? SB_LINK_POWER_3000
                 : source == SB_POWER_1A5 ? SB_LINK_POWER_1500
                                          : SB_LINK_POWER_DEFAULT;
    out->reset = sb_health_reset_reason();
    out->voice = sb_speaker_voice();
    return true;
}

static bool store_update(void)
{
    if (!sb_store_set_update(&update.st)) {
        ESP_LOGE(TAG, "the state of the update was not stored");
        return false;
    }
    return true;
}

/* Restart as soon as no sound plays or waits, in RESTART_WAIT_MS at most. What
 * is cut off then is not acknowledged, and the server sends it again. The
 * first reason stays. */
static void restart_soon(const char *why, last_act_t last)
{
    if (restart_why == NULL) {
        restart_why = why;
        restart_last = last;
        restart_by = now_ms() + RESTART_WAIT_MS;
        redraw = true;
    }
}

static void confirm_now(void)
{
    if (sb_ota_confirm()) {
        ESP_LOGI(TAG, "this firmware has proved itself and is kept");
    } else {
        ESP_LOGE(TAG, "this firmware could not be confirmed");
    }
}

static void restart_now(void)
{
    sb_announce_stop(&announce);
    (void)sb_speaker_quiet();
    sb_health_alive();
    sb_link_stop(&lnk);
    if (restart_last == LAST_CONFIRM_UPDATE) {
        /* The anti-rollback counter is an eFuse: written only with sound,
         * light and radio off (F4). An open sale comes back afterwards. */
        sb_screen_dark();
        sb_net_radio_off();
        vTaskDelay(pdMS_TO_TICKS(100)); /* the supply settles */
        confirm_now();
    } else {
        vTaskDelay(pdMS_TO_TICKS(500)); /* let the connection close */
    }
    if (restart_last == LAST_ROLL_BACK) {
        sb_ota_roll_back(); /* returns only when it failed; then the bootloader does it */
    }
    sb_health_restart(restart_why);
}

static void confirm_update(void)
{
    if (restart_last == LAST_ROLL_BACK) {
        restart_why = NULL; /* just in time */
        restart_last = LAST_NOTHING;
    }
    if (sb_ota_confirm_burns()) {
        restart_soon("the update is confirmed", LAST_CONFIRM_UPDATE);
    } else {
        confirm_now();
    }
}

static void on_ready(const sb_link_msg_t *m)
{
    next_health_log = now_ms() + 1000u; /* TLS has just been at its deepest */
    ESP_LOGI(TAG, "READY: the server is verified, %s",
             m->u.ready.has_sale ? "a sale is open" : "no open sale");
    wall_clock_from_backend(m->u.ready.time);
    sb_announce_settings(&announce, sb_menu_lang_mode(&menu, m->u.ready.cfg.lang),
                         m->u.ready.cfg.test);
    last_ready = now_ms();
    if (sb_update_on_ready(&update)) {
        confirm_update();
    }
    if (sb_setup_on_server(&setup, now_ms()) == SB_SETUP_DO_CLOSE) {
        sb_net_setup_close();
        (void)sb_announce_signal(&announce, SB_SOUND_NOTICE);
    }
}

static void io_deliver(void *ctx, const sb_link_msg_t *m)
{
    (void)ctx;
    if (m->type == SB_LINK_MSG_READY) {
        on_ready(m);
    } else if (m->type == SB_LINK_MSG_OTA_OFFER) {
        (void)sb_update_on_offer(&update, m->u.ota_offer.version, m->u.ota_offer.url,
                                 m->u.ota_offer.sha256, m->u.ota_offer.size);
        menu.update_ready = update.have_offer;
        ESP_LOGI(TAG, "update offered: %s", m->u.ota_offer.version);
    }
    sb_sale_on_message(&sale, m, now_ms());
    redraw = true;
}

/* ---- sb_sale's callbacks -------------------------------------------- */

static bool io_create(void *ctx, const char *ref, sb_paise_t amount)
{
    (void)ctx;
    return sb_link_send_sale_create(&lnk, ref, amount);
}

static bool io_cancel(void *ctx, const char *id)
{
    (void)ctx;
    return sb_link_send_sale_cancel(&lnk, id);
}

static void io_show(void *ctx, const sb_sale_view_t *view)
{
    (void)ctx;
    (void)view; /* read again when the screen is composed */
    redraw = true;
}

static void io_announce(void *ctx, const sb_sale_announce_t *what)
{
    sb_sale_announce_t say = *what;

    (void)ctx;
    say.lang = sb_menu_lang_mode(&menu, what->lang);
    if (what->repeat) {
        (void)sb_announce_repeat(&announce, &say); /* not while a payment waits */
        return;
    }
    if (!sb_announce_message(&announce, &say)) {
        ESP_LOGE(TAG, "message %llu cannot wait", (unsigned long long)what->msg);
    }
    /* A payment must be seen, whatever page is up. */
    sb_menu_close(&menu);
    last_activity = now_ms();
}

static void io_menu(void *ctx)
{
    (void)ctx;
    sb_menu_open(&menu, now_ms());
    redraw = true;
}

/* The sale is done with a message: it needs no sound, or a key confirmed it. */
static void io_handled(void *ctx, uint64_t msg)
{
    (void)ctx;
    if (key_at_work) {
        ESP_LOGI(TAG, "message %llu confirmed by a key", (unsigned long long)msg);
        sb_announce_confirmed(&announce);
    }
    sb_link_handled(&lnk, msg, now_ms());
}

/* ---- the callbacks of sb_announce ------------------------------------ */

static bool io_play(void *ctx, const sb_announce_sound_t *sound, sb_announce_limits_t limits)
{
    (void)ctx;
    dark_sound = limits == SB_ANNOUNCE_LOWEST;
    if (dark_sound) {
        sb_screen_brightness(0);
    }
    if (sb_speaker_play(sound, dark_sound ? SB_MENU_VOLUME_MIN : 100u)) {
        return true;
    }
    dark_sound = false;
    ESP_LOGE(TAG, "the speaker does not start");
    return false;
}

static bool io_note(void *ctx, uint64_t packed)
{
    (void)ctx;
    return sb_store_set_note(packed);
}

static void io_heard(void *ctx, uint64_t msg)
{
    (void)ctx;
    sb_sale_heard(&sale, msg);
    sb_link_handled(&lnk, msg, now_ms());
}

static void io_unheard(void *ctx, const sb_sale_announce_t *what)
{
    (void)ctx;
    ESP_LOGE(TAG, "message %llu was not heard: it waits for a key",
             (unsigned long long)what->msg);
    sb_sale_unheard(&sale, what, now_ms());
}

/* Between the speaker and sb_announce. In every round of the task. */
static void sounds(sb_ms_t now)
{
    sb_speaker_state_t r = sb_speaker_result();

    if (r == SB_SPEAKER_HEARD || r == SB_SPEAKER_FAILED) {
        dark_sound = false;
        sb_announce_done(&announce, r == SB_SPEAKER_HEARD, now);
    }
    sb_announce_tick(&announce, now);
    sb_source_careful(sb_announce_limits(&announce) != SB_ANNOUNCE_NORMAL);
}

/* ---- the screen ----------------------------------------------------- */

/* A payment or a notice that must be seen, also during an update. */
static bool must_be_seen(void)
{
    const sb_sale_view_t *v = sb_sale_view(&sale);

    return v->state != SB_SALE_IDLE || v->notice != SB_SALE_SAY_NONE;
}

static void compose(void)
{
    char network[SB_SETUP_SSID_SIZE + 12u];
    char ssid[SB_SETUP_SSID_SIZE];
    char text[32];
    int8_t rssi;

    if (reset_held) {
        sb_ui_message(&screen, SB_UI_AMBER, "Factory reset",
                      "Keep both keys held to erase the Wi-Fi and the settings");
    } else if (fault != APP_OK) {
        sb_ui_message(&screen, SB_UI_RED, "Fault",
                      fault_detail != NULL          ? fault_detail
                      : fault == APP_FAULT_STORAGE  ? "Storage cannot be read"
                      : fault == APP_FAULT_IDENTITY ? "Not set up at the factory"
                                                    : "No device key");
    } else if (update.busy && !must_be_seen()) {
        (void)snprintf(text, sizeof text, "Installing %u %%", ota_pct);
        sb_ui_message(&screen, SB_UI_BLUE, text, "Keep the power connected. Cancel stops it.");
    } else if (sb_setup_is_open(&setup)) {
        sb_ui_setup(&screen, &setup, SB_NET_PAGE_URL);
    } else if (sb_menu_is_open(&menu)) {
        const sb_ui_info_t info = {
            .device_id = device_id,
            .fw = esp_app_get_description()->version,
            .voice = sb_speaker_voice(),
            .network = network,
            .power = source == SB_POWER_3A0       ? "3 A"
                     : source == SB_POWER_1A5     ? "1.5 A"
                     : source == SB_POWER_DEFAULT ? "500 mA"
                                                  : "unknown",
            .link = sb_link_is_ready(&lnk) ? "connected" : down_text(down_why),
            .reset = sb_health_reset_text(),
        };

        sb_net_status(ssid, &rssi);
        (void)snprintf(network, sizeof network, ssid[0] != '\0' ? "%s %d dBm" : "not connected",
                       ssid, rssi);
        sb_ui_menu(&screen, &menu, &info, update.offer.version);
    } else {
        (void)snprintf(text, sizeof text, "Installing %u %%", ota_pct);
        const sb_ui_extra_t extra = {
            .trouble = update.busy                 ? text
                       : !have_wifi                ? "Wi-Fi is not set up"
                       : !net_up                   ? "No Wi-Fi"
                       : !sb_link_is_ready(&lnk)   ? down_text(down_why)
                       : stuck_key != SB_KEY_NONE  ? "A key is stuck"
                                                   : NULL,
            .warning = sb_announce_silent(&announce) ? "No sound. Watch the screen"
                                                     : source_warning,
#ifndef CONFIG_SB_BUILD_RELEASE
            .dev_build = true,
#endif
            .update_ready = update.have_offer,
        };

        sb_ui_sale(&screen, sb_sale_view(&sale), &extra);
    }
    sb_screen_show(&screen);
}

/* ---- events --------------------------------------------------------- */

static void link_down(void)
{
    link_wanted = false;
    sb_link_stop(&lnk);
    sb_sale_on_link_down(&sale, now_ms());
}

static void open_setup(bool from_menu)
{
    uint8_t random[SB_SETUP_RANDOM_BYTES];

    esp_fill_random(random, sizeof random);
    sb_net_leave();
    sb_setup_open(&setup, device_id, random, from_menu, now_ms());
    sb_link_wipe(random, sizeof random);
    if (!sb_net_setup_open(&setup)) {
        ESP_LOGE(TAG, "the set-up access point did not start");
    }
    ESP_LOGI(TAG, "Wi-Fi set-up is open");
}

/* To the stored network, at start-up and when set-up ends without a new one. */
static void rejoin(void)
{
    sb_setup_form_t net;

    if (sb_store_wifi(&net)) {
        have_wifi = true;
        sb_net_join(&net);
    }
    sb_link_wipe(&net, sizeof net);
}

static void do_setup(sb_setup_do_t what)
{
    switch (what) {
    case SB_SETUP_DO_STORE:
        if (!sb_store_set_wifi(&trying_net)) {
            ESP_LOGE(TAG, "the network was not stored");
        }
        have_wifi = true;
        sb_link_wipe(&trying_net, sizeof trying_net);
        break;
    case SB_SETUP_DO_STOP:
        sb_net_leave();
        sb_link_wipe(&trying_net, sizeof trying_net);
        if (setup.stored) {
            rejoin(); /* the one that worked */
        }
        break;
    case SB_SETUP_DO_CLOSE:
        sb_net_setup_close();
        if (!net_up) {
            rejoin();
        }
        break;
    case SB_SETUP_DO_NOTHING:
    default:
        break;
    }
}

static void net_event(const sb_net_event_t *n)
{
    sb_setup_step_t before = setup.step;

    switch (n->type) {
    case SB_NET_UP:
        ESP_LOGI(TAG, "network is up");
        net_up = true;
        net_up_at = now_ms();
        link_wanted = true;
        wall_clock_ask_network();
        if (sb_update_on_network(&update)) {
            (void)store_update();
        }
        do_setup(sb_setup_on_address(&setup, now_ms()));
        break;
    case SB_NET_DOWN:
        ESP_LOGW(TAG, "network is down");
        net_up = false;
        link_down();
        break;
    case SB_NET_JOIN_FAILED:
        if (++join_failures >= JOIN_TRIES) {
            do_setup(sb_setup_on_join_failed(&setup, n->why, now_ms()));
        }
        break;
    case SB_NET_PHONE_ON:
    case SB_NET_PHONE_OFF:
        sb_setup_on_phone(&setup, n->type == SB_NET_PHONE_ON, now_ms());
        break;
    case SB_NET_FORM: {
        sb_setup_form_t form;

        if (sb_net_take_form(&form) && sb_setup_on_form(&setup, now_ms())) {
            trying_net = form;
            join_failures = 0;
            if (net_up) {
                net_up = false; /* an earlier network without a server */
                link_down();
            }
            sb_net_join(&trying_net);
        }
        sb_link_wipe(&form, sizeof form);
        break;
    }
    default:
        break;
    }
    if (setup.step != before && sb_setup_is_open(&setup)) {
        sb_net_setup_update(&setup);
    }
}

static void menu_key(sb_key_t key)
{
    switch (sb_menu_on_key(&menu, key, now_ms())) {
    case SB_MENU_DO_VOLUME:
        sb_speaker_volume(menu.volume_pct);
        (void)sb_announce_signal(&announce, SB_SOUND_NOTICE);
        (void)sb_store_set_menu(menu.volume_pct, (uint8_t)menu.lang);
        break;
    case SB_MENU_DO_LANGUAGE:
        (void)sb_store_set_menu(menu.volume_pct, (uint8_t)menu.lang);
        break;
    case SB_MENU_DO_SETUP:
        open_setup(true);
        break;
    case SB_MENU_DO_UPDATE:
        sb_update_confirm(&update);
        break;
    case SB_MENU_DO_NOTHING:
    case SB_MENU_DO_REDRAW:
    case SB_MENU_DO_CLOSE:
    default:
        break;
    }
}

static void sale_key(sb_key_t key)
{
    key_at_work = true;
    sb_sale_on_key(&sale, key, now_ms());
    key_at_work = false;
}

static void pressed(sb_key_t key)
{
    stuck_key = SB_KEY_NONE;
    if (fault != APP_OK || reset_held || restart_why != NULL) {
        return;
    }
    if (update.busy) {
        if (key == SB_KEY_CANCEL) {
            sb_ota_cancel();
        } else if (key == SB_KEY_ENTER && must_be_seen()) {
            sale_key(key);
        }
    } else if (sb_setup_is_open(&setup)) {
        if (key == SB_KEY_CANCEL && setup.from_menu) {
            sb_setup_close(&setup);
            do_setup(SB_SETUP_DO_CLOSE);
        }
    } else if (sb_menu_is_open(&menu)) {
        menu_key(key);
    } else if (key == SB_KEY_MENU && !have_wifi) {
        open_setup(false);
    } else {
        sale_key(key);
    }
}

static void key_event(sb_keys_what_t what, sb_key_t key)
{
    last_activity = now_ms();
    switch (what) {
    case SB_KEYS_PRESS: pressed(key); break;
    case SB_KEYS_STUCK: stuck_key = key; break;
    case SB_KEYS_RESET_HELD: reset_held = true; break;
    case SB_KEYS_RESET_OFF: reset_held = false; break;
    case SB_KEYS_RESET_NOW:
        reset_held = false;
        if (fault != APP_FAULT_STORAGE && fault != APP_FAULT_OPEN && sb_store_forget_shop()) {
            restart_soon("factory reset", LAST_NOTHING);
        }
        break;
    default: break;
    }
}

static void ws_event(const sb_ws_event_t *w)
{
    sb_ms_t now = now_ms();

    switch (w->type) {
    case SB_WS_OPEN: sb_link_on_open(&lnk, w->conn, w->subprotocol_ok, now); break;
    case SB_WS_TEXT:
        sb_link_on_text(&lnk, w->conn, w->data, w->len, now);
        sb_ws_taken();
        break;
    case SB_WS_BINARY:
        sb_link_on_binary(&lnk, w->conn, w->data, w->len, now);
        sb_ws_taken();
        break;
    case SB_WS_PONG: sb_link_on_pong(&lnk, w->conn, now); break;
    case SB_WS_CLOSED:
        ESP_LOGI(TAG, "connection %u: closed, code %u", (unsigned)w->conn, w->code);
        wall_clock_from_certificate(w->certificate_time);
        sb_link_on_closed(&lnk, w->conn, w->code, now);
        break;
    default: break;
    }
}

static void ota_event(sb_ota_stage_t stage, uint8_t pct, const char *error)
{
    ota_pct = pct;
    switch (stage) {
    case SB_OTA_CHECKED:
        sb_update_on_installed(&update);
        sb_ota_go_on(store_update()); /* first the record, then the switch */
        break;
    case SB_OTA_DONE:
        if (error == NULL) {
            restart_soon("the update starts", LAST_NOTHING);
        } else if (strcmp(error, SB_OTA_CANCELLED) == 0) {
            sb_update_on_cancelled(&update, now_ms());
        } else {
            bool recorded = update.st.trying[0] != '\0';

            ESP_LOGW(TAG, "the update failed: %s", error);
            sb_update_on_failed(&update, error, now_ms());
            if (recorded) {
                (void)store_update();
            }
        }
        break;
    case SB_OTA_PROGRESS:
    default: break;
    }
}

/* ---- the clockwork -------------------------------------------------- */

static bool shop_is_idle(void)
{
    const sb_sale_view_t *v = sb_sale_view(&sale);

    return v->state == SB_SALE_IDLE && v->entry[0] == '\0' && v->notice == SB_SALE_SAY_NONE &&
           !sb_menu_is_open(&menu) && !sb_setup_is_open(&setup);
}

static void tick(void)
{
    sb_ms_t now = now_ms();
    bool idle;

    if (link_wanted && net_up && (wall_clock_is_set() || now - net_up_at >= CLOCK_WAIT_MS)) {
        link_wanted = false;
        sb_link_start(&lnk, now);
    }
    sb_link_tick(&lnk, now);
    sb_sale_tick(&sale, now);
    if (sb_menu_tick(&menu, now) != SB_MENU_DO_NOTHING) {
        redraw = true;
    }
    if (sb_setup_is_open(&setup)) {
        sb_setup_step_t before = setup.step;

        do_setup(sb_setup_tick(&setup, now));
        if (setup.step != before) {
            sb_net_setup_update(&setup);
            redraw = true;
        }
    }

    idle = shop_is_idle();
    if (idle && !was_idle) {
        idle_since = now;
    }
    was_idle = idle;
    if (restart_why == NULL && sb_update_trial_over(&update, now)) {
        ESP_LOGE(TAG, "no connection since the update: going back");
        restart_soon("back to the firmware before", LAST_ROLL_BACK);
    }
    if (restart_why == NULL &&
        sb_update_start_now(&update,
                            idle && sb_link_is_ready(&lnk) && !sb_announce_busy(&announce),
                            idle_since, wall_clock_now(), now)) {
        ota_pct = 0;
        redraw = true;
        if (!sb_ota_start(&update.offer, on_ota)) {
            sb_update_on_failed(&update, "no memory", now);
        }
    }
    if (update.have_result && sb_link_is_ready(&lnk) &&
        sb_link_send_ota_result(&lnk, update.result_version, update.result_ok,
                                update.result_detail) &&
        sb_update_result_sent(&update)) {
        (void)store_update();
    }

    if (now >= next_health_log) {
        next_health_log = now + HEALTH_LOG_MS;
        sb_health_log();
    }
    sb_screen_brightness(dark_sound                                         ? 0u
                         : idle && now - last_activity >= DIM_AFTER_MS ? DIM_PCT
                                                                       : 100u);

    /* Last resorts. */
    if (sb_ws_busy_ms() > SB_WS_HUNG_MS) {
        restart_soon("the network worker hangs", LAST_NOTHING);
    }
    if (sb_link_is_ready(&lnk) || !have_wifi) {
        last_ready = now;
    } else if (!update.busy && now - last_ready > DEAF_RESTART_MS &&
               now - last_activity > DEAF_QUIET_MS) {
        /* Whatever is on the screen: an open sale comes back after "ready". */
        restart_soon("no backend for an hour", LAST_NOTHING);
    }
    if (restart_why != NULL && (!sb_announce_busy(&announce) || now >= restart_by)) {
        restart_now();
    }
}

/* Before the first sound, and before the limits of the USB source are set. */
static void init_sounds(void)
{
    const sb_announce_io_t io = {
        .play = io_play,
        .note = io_note,
        .handled = io_heard,
        .unheard = io_unheard,
    };
    bool stored = fault != APP_FAULT_STORAGE && fault != APP_FAULT_OPEN;
    uint64_t last = 0;

    if (stored && !sb_store_last_msg(&last)) {
        last = 0;
    }
    if (sb_announce_init(&announce, &io, stored ? sb_store_note() : 0u, last,
                         sb_health_reset_reason())) {
        sb_health_low_voltage();
    }
    if (announce.note.level > 0u) {
        ESP_LOGW(TAG, "restarted during a sound: level %u", (unsigned)announce.note.level);
    }
    if (stored && sb_health_reset_reason() == SB_LINK_RESET_BROWNOUT) {
        ESP_LOGW(TAG, "restart by low voltage, number %u", (unsigned)sb_store_count_brownout());
    }
}

static bool init_all(void)
{
    const sb_link_io_t link_io = {
        .hmac_dev = io_hmac_dev,
        .hmac_key = io_hmac_key,
        .random = io_random,
        .store_last_msg = io_store,
        .connect = io_connect,
        .send_text = io_text,
        .send_binary = io_binary,
        .send_ping = io_ping,
        .close = io_close,
        .schedule_reconnect = io_down,
        .deliver = io_deliver,
        .get_status = io_status,
    };
    const sb_sale_io_t sale_io = {
        .random = io_random,
        .send_create = io_create,
        .send_cancel = io_cancel,
        .show = io_show,
        .announce = io_announce,
        .menu = io_menu,
        .handled = io_handled,
    };
    sb_link_config_t cfg = {
        .device_id = device_id,
        .fw_version = esp_app_get_description()->version,
    };
    sb_update_state_t stored;
    bool rolled_back;
    uint8_t volume;
    uint8_t lang;

    if (!sb_sale_init(&sale, &sale_io, SB_QR_MAX_PAYLOAD)) {
        return false;
    }
    if (fault != APP_OK) {
        return true;
    }
    if (!sb_store_identity(device_id, host)) {
        fault = APP_FAULT_IDENTITY;
        return true;
    }
    cfg.has_last_msg = sb_store_last_msg(&cfg.last_msg);
    /* 0: none yet. The emulator's power-cut test judges by this number. */
    ESP_LOGI(TAG, "device %s, last message %llu", device_id, (unsigned long long)cfg.last_msg);
    sb_store_menu(&volume, &lang);
    sb_menu_init(&menu, volume, lang);
    sb_speaker_volume(menu.volume_pct);
    sb_store_update(&stored);
    stored.trying[sizeof stored.trying - 1u] = '\0';
    rolled_back = stored.trying[0] != '\0' && strcmp(stored.trying, cfg.fw_version) != 0 &&
                  sb_ota_rolled_back(stored.trying);
    if (sb_update_init(&update, cfg.fw_version, &stored, sb_ota_on_trial(), rolled_back,
                       sb_ota_slot_size(), now_ms())) {
        ESP_LOGW(TAG, "version %s %s", stored.trying,
                 rolled_back ? "was rolled back" : "never started");
        (void)store_update();
    }
    wall_clock_init();
    return sb_link_init(&lnk, &link_io, &cfg) && sb_ws_init(host, on_ws);
}

static void start_parts(void)
{
    sb_link_reset_t why = sb_health_reset_reason();

    /* A part that does not start must not stop the others: without a panel
     * the voice still works, and the other way round. */
    if (!sb_screen_init()) {
        ESP_LOGE(TAG, "no display");
    }
    sb_health_alive();
    sb_health_feed();
    if (!sb_source_init(why == SB_LINK_RESET_BROWNOUT ||
                            sb_announce_limits(&announce) != SB_ANNOUNCE_NORMAL,
                        on_source)) {
        ESP_LOGE(TAG, "no USB source reading");
    }
    if (!sb_speaker_init()) {
        ESP_LOGE(TAG, "no sound");
    }
    sb_health_alive();
    sb_health_feed();
    if (!sb_keys_init(on_key, why == SB_LINK_RESET_POWERON)) {
        ESP_LOGE(TAG, "no keypad");
    }
}

static void task(void *arg)
{
    bool ok;

    (void)arg;
    sb_health_watch();
    sb_health_feed();
    init_sounds();
    start_parts();
    ok = init_all();
    if (!sb_screen_panel_found()) {
        ESP_LOGE(TAG, "the display does not answer");
        (void)sb_announce_signal(&announce, SB_SOUND_ALERT); /* it cannot say so itself */
    }
    if (ok && fault == APP_OK) {
        ok = sb_net_init(on_net);
        if (ok) {
            rejoin();
            if (!have_wifi) {
                open_setup(false);
            }
        }
    }
    if (!ok) {
        sb_health_restart("a part of the application did not start");
    }
    redraw = true;
    for (;;) {
        ev_t ev;

        sb_health_alive();
        sb_health_feed();
        if (redraw) {
            redraw = false;
            compose();
        }
        if (xQueueReceive(events, &ev, pdMS_TO_TICKS(TICK_MS)) == pdTRUE) {
            switch (ev.type) {
            case EV_KEY: key_event(ev.u.key.what, ev.u.key.key); break;
            case EV_WS: ws_event(&ev.u.ws); break;
            case EV_NET: net_event(&ev.u.net); break;
            case EV_SOURCE:
                source = ev.u.source.cls;
                source_warning = ev.u.source.warning;
                sb_announce_weak(&announce, source != SB_POWER_1A5 && source != SB_POWER_3A0);
                break;
            case EV_OTA: ota_event(ev.u.ota.stage, ev.u.ota.pct, ev.u.ota.error); break;
            default: break;
            }
            if (ev.type != EV_WS) {
                redraw = true;
            }
        }
        sounds(now_ms());
        if (fault == APP_OK) {
            tick();
        }
    }
}

bool app_start(app_fault_t why, const char *detail)
{
    fault = why;
    fault_detail = detail;
    events = xQueueCreate(32, sizeof(ev_t));
    return events != NULL && xTaskCreate(task, "app", 8192, NULL, 7, NULL) == pdPASS;
}
