/* sb_update.c - see sb_update.h. */
#include "sb_update.h"

#include <string.h>

static bool same(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/* Copies up to the room there is; reports whether it all fitted. */
static bool copy(char *dst, size_t cap, const char *src)
{
    size_t len = src == NULL ? 0u : strlen(src);
    bool fits = len < cap;

    if (!fits) {
        len = 0;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
    return fits;
}

static void result(sb_update_t *u, const char *version, bool ok, const char *detail)
{
    u->have_result = true;
    u->result_ok = ok;
    u->result_detail = detail;
    (void)copy(u->result_version, sizeof u->result_version, version);
}

bool sb_update_init(sb_update_t *u, const char *running, const char *trying, const char *refused,
                    bool on_trial, uint32_t slot_size, sb_ms_t now)
{
    if (u == NULL) {
        return false;
    }
    memset(u, 0, sizeof *u);
    (void)copy(u->running, sizeof u->running, running);
    (void)copy(u->trying, sizeof u->trying, trying);
    (void)copy(u->refused, sizeof u->refused, refused);
    u->slot_size = slot_size;
    u->on_trial = on_trial;
    u->trial_end = now + SB_UPDATE_TRIAL_MS;
    if (u->trying[0] == '\0') {
        return false;
    }
    if (same(u->trying, u->running)) {
        if (!on_trial) {
            result(u, u->trying, true, "installed");
        }
        return false; /* kept until the server has the result */
    }
    result(u, u->trying, false, "rolled back");
    (void)copy(u->refused, sizeof u->refused, u->trying);
    return true;
}

bool sb_update_on_offer(sb_update_t *u, const char *version, const char *url,
                        const uint8_t sha256[32], uint32_t size)
{
    size_t i;

    if (u == NULL || version == NULL || url == NULL || sha256 == NULL || u->busy) {
        return false;
    }
    if (version[0] == '\0' || strlen(version) >= SB_UPDATE_VERSION_SIZE ||
        strlen(url) >= SB_UPDATE_URL_SIZE || strncmp(url, "https://", 8u) != 0 || size == 0u ||
        size > u->slot_size) {
        return false;
    }
    for (i = 0; version[i] != '\0'; i++) {
        if (version[i] < 0x20 || version[i] > 0x7E) {
            return false;
        }
    }
    if (same(version, u->running) || same(version, u->refused)) {
        return false;
    }
    if (!u->have_offer || !same(version, u->offer.version) ||
        memcmp(sha256, u->offer.sha256, 32u) != 0) {
        u->confirmed = false;
        u->tries = 0;
        u->next_try = 0;
    }
    (void)copy(u->offer.version, sizeof u->offer.version, version);
    (void)copy(u->offer.url, sizeof u->offer.url, url);
    memcpy(u->offer.sha256, sha256, 32u);
    u->offer.size = size;
    u->have_offer = true;
    return true;
}

void sb_update_confirm(sb_update_t *u)
{
    if (u->have_offer && !u->busy) {
        u->confirmed = true;
        u->tries = 0;
        u->next_try = 0;
    }
}

static bool quiet_hour(uint64_t unix_time)
{
    uint64_t minute;

    if (unix_time == 0u) {
        return false;
    }
    minute = (unix_time + SB_UPDATE_UTC_OFFSET_S) / 60u % 1440u;
    return minute >= SB_UPDATE_QUIET_FROM_MIN && minute < SB_UPDATE_QUIET_TO_MIN;
}

bool sb_update_start_now(sb_update_t *u, bool idle, sb_ms_t idle_since, uint64_t unix_time,
                         sb_ms_t now)
{
    if (!u->have_offer || u->busy || u->on_trial || !idle || u->tries >= SB_UPDATE_TRIES ||
        now < u->next_try) {
        return false;
    }
    if (!u->confirmed && !(quiet_hour(unix_time) && now >= idle_since &&
                           now - idle_since >= SB_UPDATE_IDLE_MS)) {
        return false;
    }
    u->busy = true;
    u->tries++;
    return true;
}

void sb_update_on_installed(sb_update_t *u)
{
    u->busy = false;
    (void)copy(u->trying, sizeof u->trying, u->offer.version);
}

void sb_update_on_failed(sb_update_t *u, const char *detail, sb_ms_t now)
{
    u->busy = false;
    u->next_try = now + SB_UPDATE_RETRY_MS;
    if (u->tries >= SB_UPDATE_TRIES) {
        result(u, u->offer.version, false, detail);
        u->confirmed = false;
    }
}

bool sb_update_on_ready(sb_update_t *u)
{
    if (!u->on_trial) {
        return false;
    }
    u->on_trial = false;
    /* Also for an image that was flashed by hand and marked as new. */
    if (same(u->trying, u->running)) {
        result(u, u->trying, true, "installed");
    }
    return true;
}

bool sb_update_trial_over(const sb_update_t *u, sb_ms_t now)
{
    return u->on_trial && now >= u->trial_end;
}

bool sb_update_result_sent(sb_update_t *u)
{
    u->have_result = false;
    if (u->trying[0] == '\0') {
        return false;
    }
    u->trying[0] = '\0';
    return true;
}
