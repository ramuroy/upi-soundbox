/* wall_clock.c - see wall_clock.h. */
#include "wall_clock.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "sb_clock.h"
#include "sb_store.h"

#define DAY_S 86400u

static const char *TAG = "clock";
static atomic_bool set;
static bool from_backend;
static bool asked;
static uint64_t stored_floor;
static uint64_t floor_now; /* a time that has certainly passed */

/* The build day from "Dec 25 2026", less one day for time zones. */
static uint64_t build_time(void)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char *d = esp_app_get_description()->date;
    struct tm t = { 0 };
    char name[4] = { d[0], d[1], d[2], '\0' };
    const char *m = strstr(months, name);

    if (m == NULL) {
        return 0;
    }
    t.tm_mon = (int)(m - months) / 3;
    t.tm_mday = atoi(d + 4);
    t.tm_year = atoi(d + 7) - 1900;
    return (uint64_t)mktime(&t) - DAY_S; /* the zone is UTC: none is set */
}

static void set_to(uint64_t unix_time)
{
    const struct timeval tv = { .tv_sec = (time_t)unix_time };

    (void)settimeofday(&tv, NULL);
}

static void ntp_answer(struct timeval *tv)
{
    /* It is in the system clock already. */
    if (!sb_clock_believes_ntp((uint64_t)tv->tv_sec, floor_now)) {
        ESP_LOGW(TAG, "NTP gave a time that has passed: not used");
        set_to(floor_now);
        return;
    }
    atomic_store(&set, true);
}

void wall_clock_init(void)
{
    uint64_t built = build_time();
    uint64_t now = (uint64_t)time(NULL);

    stored_floor = sb_store_time_floor();
    floor_now = built > stored_floor ? built : stored_floor;
    if (now < floor_now) {
        set_to(floor_now);
    }
}

void wall_clock_ask_network(void)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");

    if (from_backend || asked) {
        return;
    }
    cfg.sync_cb = ntp_answer;
    asked = esp_netif_sntp_init(&cfg) == ESP_OK;
}

bool wall_clock_is_set(void)
{
    return atomic_load(&set);
}

void wall_clock_from_certificate(uint64_t first_day)
{
    if (sb_clock_may_raise((uint64_t)time(NULL), wall_clock_is_set(), first_day)) {
        ESP_LOGW(TAG, "moved up to the first day of the server's certificate");
        floor_now = first_day; /* true until the restart; not stored */
        set_to(first_day);
    }
}

void wall_clock_from_backend(uint64_t unix_time)
{
    uint64_t now = (uint64_t)time(NULL);

    if (asked) {
        esp_netif_sntp_deinit(); /* from here on only the backend counts */
        asked = false;
    }
    from_backend = true;
    if (now + 2u < unix_time || unix_time + 2u < now) {
        ESP_LOGI(TAG, "set from the backend");
        set_to(unix_time);
    }
    atomic_store(&set, true);
    /* Once a day is enough, and easy on the flash. */
    if (unix_time > stored_floor + DAY_S && sb_store_set_time_floor(unix_time)) {
        stored_floor = unix_time;
    }
}

uint64_t wall_clock_now(void)
{
    return atomic_load(&set) ? (uint64_t)time(NULL) : 0u;
}
