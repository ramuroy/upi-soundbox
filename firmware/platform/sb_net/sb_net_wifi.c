/* sb_net_wifi.c - see sb_net.h. The real network: the module's radio. */
#include <stdatomic.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mbedtls/platform_util.h"
#include "sb_board.h"
#include "sb_net.h"
#include "sb_portal.h"

static const char *TAG = "net";
static sb_net_event_fn on_event;
static esp_timer_handle_t retry_timer;

/* The network to join. The driver refuses new settings while it still leaves
 * the old network, so they are applied by retry(), again and again until it
 * takes them: joining the old network by mistake would make set-up store a
 * password that nobody has tried. */
static SemaphoreHandle_t lock;
static wifi_config_t station; /* under lock */
static bool fresh;            /* under lock: station is not in the driver yet */

/* Used by the event task, the timer task and the application task. */
static atomic_bool wanted; /* a network was given: keep trying */
static atomic_bool linked; /* associated, perhaps without an address yet */
static atomic_bool has_addr;
static atomic_bool ap_open;
static atomic_uint retry_step;
static atomic_bool limited = true; /* until the source is known */
static atomic_int phones;

static void tell(sb_net_event_type_t type, sb_setup_why_t why)
{
    const sb_net_event_t ev = { .type = type, .why = why };

    on_event(&ev);
}

static void apply_power(void)
{
    /* The unit is a quarter of a dBm. */
    int8_t q = (int8_t)(4 * (atomic_load(&limited) ? SB_WEAK_WIFI_DBM : SB_FULL_WIFI_DBM));
    esp_err_t err = esp_wifi_set_max_tx_power(q);

    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_STARTED && err != ESP_ERR_WIFI_NOT_INIT) {
        ESP_LOGW(TAG, "transmit power not set: %s", esp_err_to_name(err));
    }
}

#define SETTLE_US 100000u

static void retry_later(void);

/* The only place that connects. Timer task. */
static void retry(void *arg)
{
    bool again = false;

    (void)arg;
    if (!atomic_load(&wanted)) {
        return;
    }
    (void)xSemaphoreTake(lock, portMAX_DELAY);
    if (fresh) {
        if (atomic_load(&linked)) {
            (void)esp_wifi_disconnect();
            again = true;
        } else if (esp_wifi_set_config(WIFI_IF_STA, &station) != ESP_OK) {
            again = true;
        } else {
            fresh = false;
            mbedtls_platform_zeroize(&station, sizeof station);
        }
    }
    (void)xSemaphoreGive(lock);
    if (again) {
        (void)esp_timer_start_once(retry_timer, SETTLE_US);
    } else if (!atomic_load(&linked)) {
        /* Harmless while an attempt is under way: the driver says so. */
        esp_err_t err = esp_wifi_connect();

        if (err != ESP_OK) {
            /* No attempt, so no event will follow that starts the next one.
             * It happens while a scan runs. */
            ESP_LOGW(TAG, "not connecting: %s", esp_err_to_name(err));
            retry_later();
        }
    }
}

static void retry_later(void)
{
    static const uint8_t seconds[] = { 1, 2, 4, 8, 15, 30 };
    unsigned step = atomic_load(&retry_step);

    if (step + 1u < sizeof seconds) {
        atomic_store(&retry_step, step + 1u);
    }
    (void)esp_timer_stop(retry_timer);
    (void)esp_timer_start_once(retry_timer, (uint64_t)seconds[step] * 1000000u);
}

static sb_setup_why_t why_of(uint8_t reason)
{
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return SB_SETUP_WHY_NOT_FOUND;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        return SB_SETUP_WHY_PASSWORD;
    default:
        return SB_SETUP_WHY_NO_ADDRESS;
    }
}

static void scan_done(void)
{
    static wifi_ap_record_t rec[SB_PORTAL_MAX_NETS];
    static sb_setup_net_t list[SB_PORTAL_MAX_NETS];
    uint16_t n = SB_PORTAL_MAX_NETS;
    size_t count = 0;
    unsigned i;

    if (esp_wifi_scan_get_ap_records(&n, rec) != ESP_OK) {
        return;
    }
    for (i = 0; i < n; i++) {
        size_t j;

        /* Strongest first; the same name again is another access point of the
         * same network. */
        for (j = 0; j < count && strncmp(list[j].ssid, (const char *)rec[i].ssid, 32) != 0; j++) {
        }
        if (j < count || rec[i].ssid[0] == 0u) {
            continue;
        }
        memcpy(list[count].ssid, rec[i].ssid, SB_SETUP_SSID_BYTES);
        list[count].ssid[SB_SETUP_SSID_BYTES] = '\0';
        list[count].rssi_dbm = rec[i].rssi;
        list[count].open = rec[i].authmode == WIFI_AUTH_OPEN;
        count++;
    }
    sb_portal_set_nets(list, count);
    ESP_LOGI(TAG, "%u networks in range", (unsigned)count);
}

static void event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        atomic_store(&has_addr, true);
        atomic_store(&retry_step, 0u);
        tell(SB_NET_UP, SB_SETUP_WHY_NONE);
        return;
    }
    if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (atomic_exchange(&has_addr, false)) {
            tell(SB_NET_DOWN, SB_SETUP_WHY_NONE);
        }
        return;
    }
    if (base != WIFI_EVENT) {
        return;
    }
    switch (id) {
    case WIFI_EVENT_STA_START:
    case WIFI_EVENT_AP_START:
        apply_power();
        break;
    case WIFI_EVENT_STA_CONNECTED:
        atomic_store(&linked, true);
        break;
    case WIFI_EVENT_STA_DISCONNECTED: {
        const wifi_event_sta_disconnected_t *d = data;
        bool had = atomic_exchange(&has_addr, false);

        atomic_store(&linked, false);
        ESP_LOGI(TAG, "not connected, reason %u", d->reason);
        if (had) {
            tell(SB_NET_DOWN, SB_SETUP_WHY_NONE);
        } else if (atomic_load(&wanted) && d->reason != WIFI_REASON_ASSOC_LEAVE) {
            tell(SB_NET_JOIN_FAILED, why_of(d->reason));
        }
        if (atomic_load(&wanted)) {
            retry_later();
        }
        break;
    }
    case WIFI_EVENT_SCAN_DONE:
        if (atomic_load(&ap_open)) {
            scan_done();
        }
        break;
    case WIFI_EVENT_AP_STACONNECTED:
        if (atomic_fetch_add(&phones, 1) == 0) {
            tell(SB_NET_PHONE_ON, SB_SETUP_WHY_NONE);
        }
        break;
    case WIFI_EVENT_AP_STADISCONNECTED:
        if (atomic_fetch_sub(&phones, 1) == 1) {
            tell(SB_NET_PHONE_OFF, SB_SETUP_WHY_NONE);
        }
        break;
    default:
        break;
    }
}

bool sb_net_init(sb_net_event_fn fn)
{
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    const esp_timer_create_args_t t = { .callback = retry, .name = "wifi_retry" };
    wifi_country_t country = { .cc = "IN", .schan = 1, .nchan = 13, .policy = WIFI_COUNTRY_POLICY_MANUAL };
    esp_err_t err;

    on_event = fn;
    lock = xSemaphoreCreateMutex();
    if (lock == NULL || !sb_portal_init() || esp_netif_init() != ESP_OK ||
        esp_event_loop_create_default() != ESP_OK || esp_timer_create(&t, &retry_timer) != ESP_OK ||
        esp_netif_create_default_wifi_sta() == NULL || esp_netif_create_default_wifi_ap() == NULL) {
        return false;
    }
    err = esp_wifi_init(&init);
    if (err == ESP_OK) {
        err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event, NULL);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_country(&country);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_mode(WIFI_MODE_STA);
    }
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi did not start: %s", esp_err_to_name(err));
        return false;
    }
    /* Mains powered: do not sleep between beacons, a payment must be heard
     * at once. */
    (void)esp_wifi_set_ps(WIFI_PS_NONE);
    return true;
}

void sb_net_join(const sb_setup_form_t *net)
{
    wifi_config_t cfg = {
        .sta = {
            .scan_method = WIFI_ALL_CHANNEL_SCAN,
            .sort_method = WIFI_CONNECT_AP_BY_SIGNAL,
            .pmf_cfg = { .capable = true, .required = false },
            .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
        },
    };

    /* An open network only when no password was given: a twin without a
     * password must not catch a device that expects one. */
    cfg.sta.threshold.authmode = net->pass[0] != '\0' ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    memcpy(cfg.sta.ssid, net->ssid, strnlen(net->ssid, sizeof cfg.sta.ssid));
    memcpy(cfg.sta.password, net->pass, strnlen(net->pass, sizeof cfg.sta.password));
    (void)xSemaphoreTake(lock, portMAX_DELAY);
    station = cfg;
    fresh = true;
    (void)xSemaphoreGive(lock);
    mbedtls_platform_zeroize(&cfg, sizeof cfg);
    atomic_store(&retry_step, 0u);
    atomic_store(&wanted, true);
    (void)esp_wifi_disconnect();
    (void)esp_timer_stop(retry_timer);
    (void)esp_timer_start_once(retry_timer, SETTLE_US);
}

void sb_net_leave(void)
{
    atomic_store(&wanted, false);
    (void)esp_timer_stop(retry_timer);
    (void)esp_wifi_disconnect();
}

bool sb_net_setup_open(const sb_setup_t *s)
{
    const wifi_scan_config_t scan = { .show_hidden = false };
    wifi_config_t cfg = {
        .ap = {
            .channel = 1,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .max_connection = 2,
            .pmf_cfg = { .capable = true, .required = false },
        },
    };
    esp_err_t err;

    _Static_assert(sizeof s->ap_ssid <= sizeof cfg.ap.ssid, "SSID");
    _Static_assert(sizeof s->ap_pass <= sizeof cfg.ap.password, "password");
    cfg.ap.ssid_len = (uint8_t)strlen(s->ap_ssid);
    memcpy(cfg.ap.ssid, s->ap_ssid, cfg.ap.ssid_len);
    memcpy(cfg.ap.password, s->ap_pass, strlen(s->ap_pass));
    atomic_store(&phones, 0);
    err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_AP, &cfg);
    }
    mbedtls_platform_zeroize(&cfg, sizeof cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the access point did not start: %s", esp_err_to_name(err));
        (void)esp_wifi_set_mode(WIFI_MODE_STA);
        return false;
    }
    atomic_store(&ap_open, true);
    sb_portal_set_state(s);
    if (esp_wifi_scan_start(&scan, false) != ESP_OK) {
        ESP_LOGW(TAG, "no scan: the page shows no list");
    }
    return sb_portal_start(on_event);
}

void sb_net_setup_update(const sb_setup_t *s)
{
    sb_portal_set_state(s);
}

void sb_net_setup_close(void)
{
    sb_portal_stop();
    atomic_store(&ap_open, false);
    (void)esp_wifi_set_mode(WIFI_MODE_STA);
}

bool sb_net_take_form(sb_setup_form_t *out)
{
    return sb_portal_take_form(out);
}

void sb_net_limit_power(bool low)
{
    atomic_store(&limited, low);
    apply_power();
}

void sb_net_status(char ssid[SB_SETUP_SSID_SIZE], int8_t *rssi_dbm)
{
    wifi_ap_record_t ap;

    ssid[0] = '\0';
    *rssi_dbm = 0;
    if (atomic_load(&has_addr) && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        memcpy(ssid, ap.ssid, SB_SETUP_SSID_BYTES);
        ssid[SB_SETUP_SSID_BYTES] = '\0';
        *rssi_dbm = ap.rssi;
    }
}

void sb_net_radio_off(void)
{
    (void)esp_wifi_stop();
}
