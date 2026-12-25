/* sb_setup.c - see sb_setup.h. */
#include "sb_setup.h"

#include <string.h>

/* 32 symbols without 0/O, 1/l/I: easy to read off the screen if the QR fails. */
static const char symbols[33] = "abcdefghjkmnpqrstuvwxyz23456789A";

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;

    while (n > 0u) {
        *v++ = 0u;
        n--;
    }
}

static void enter(sb_setup_t *s, sb_setup_step_t step, sb_ms_t deadline)
{
    s->step = step;
    s->deadline = deadline;
}

/* Waiting for the shopkeeper: only a set-up from the menu runs out. */
static sb_ms_t idle_deadline(const sb_setup_t *s, sb_ms_t now)
{
    return s->from_menu ? now + SB_SETUP_IDLE_MS : 0u;
}

void sb_setup_open(sb_setup_t *s, const char *device_id, const uint8_t *random, bool from_menu,
                   sb_ms_t now)
{
    static const char prefix[] = "soundbox-";
    size_t id_len;
    size_t i;

    if (s == NULL || device_id == NULL || random == NULL) {
        return;
    }
    memset(s, 0, sizeof *s);
    s->from_menu = from_menu;
    id_len = strlen(device_id);
    memcpy(s->ap_ssid, prefix, sizeof prefix);
    memcpy(s->ap_ssid + sizeof prefix - 1u, device_id + (id_len > 4u ? id_len - 4u : 0u),
           (id_len > 4u ? 4u : id_len) + 1u);
    for (i = 0; i < SB_SETUP_AP_PASS_CHARS; i++) {
        s->ap_pass[i] = symbols[random[i] & 31u];
    }
    for (i = 0; i < SB_SETUP_TOKEN_CHARS; i++) {
        s->token[i] = symbols[random[SB_SETUP_AP_PASS_CHARS + i] & 31u];
    }
    enter(s, SB_SETUP_JOIN_AP, idle_deadline(s, now));
}

void sb_setup_close(sb_setup_t *s)
{
    if (s != NULL) {
        wipe(s, sizeof *s);
        s->step = SB_SETUP_OFF;
    }
}

bool sb_setup_is_open(const sb_setup_t *s)
{
    return s != NULL && s->step != SB_SETUP_OFF && s->step != SB_SETUP_DONE;
}

void sb_setup_on_phone(sb_setup_t *s, bool joined, sb_ms_t now)
{
    if (joined && s->step == SB_SETUP_JOIN_AP) {
        enter(s, SB_SETUP_OPEN_PAGE, idle_deadline(s, now));
    } else if (!joined && (s->step == SB_SETUP_OPEN_PAGE || s->step == SB_SETUP_FAILED)) {
        s->why = SB_SETUP_WHY_NONE;
        enter(s, SB_SETUP_JOIN_AP, idle_deadline(s, now));
    }
}

bool sb_setup_on_form(sb_setup_t *s, sb_ms_t now)
{
    if (s->step != SB_SETUP_JOIN_AP && s->step != SB_SETUP_OPEN_PAGE &&
        s->step != SB_SETUP_FAILED) {
        return false;
    }
    s->why = SB_SETUP_WHY_NONE;
    enter(s, SB_SETUP_TRYING, now + SB_SETUP_JOIN_MS);
    return true;
}

sb_setup_do_t sb_setup_on_address(sb_setup_t *s, sb_ms_t now)
{
    if (s->step == SB_SETUP_TRYING) {
        s->stored = true;
        enter(s, SB_SETUP_CHECKING, now + SB_SETUP_CHECK_MS);
        return SB_SETUP_DO_STORE;
    }
    if (s->stored && sb_setup_is_open(s) && s->step != SB_SETUP_CHECKING) {
        s->why = SB_SETUP_WHY_NONE; /* the stored network is back */
        enter(s, SB_SETUP_CHECKING, now + SB_SETUP_CHECK_MS);
    }
    return SB_SETUP_DO_NOTHING;
}

sb_setup_do_t sb_setup_on_join_failed(sb_setup_t *s, sb_setup_why_t why, sb_ms_t now)
{
    bool other = s->step == SB_SETUP_TRYING; /* than the stored one */

    if (!other && s->step != SB_SETUP_CHECKING) {
        return SB_SETUP_DO_NOTHING;
    }
    s->why = why;
    enter(s, SB_SETUP_FAILED, idle_deadline(s, now));
    return other ? SB_SETUP_DO_STOP : SB_SETUP_DO_NOTHING;
}

sb_setup_do_t sb_setup_on_server(sb_setup_t *s, sb_ms_t now)
{
    (void)now;
    /* In TRYING the answer came through the network before. */
    if (!sb_setup_is_open(s) || !s->stored || s->step == SB_SETUP_TRYING) {
        return SB_SETUP_DO_NOTHING;
    }
    sb_setup_close(s);
    s->step = SB_SETUP_DONE;
    return SB_SETUP_DO_CLOSE;
}

sb_setup_do_t sb_setup_tick(sb_setup_t *s, sb_ms_t now)
{
    if (s->deadline == 0u || now < s->deadline) {
        return SB_SETUP_DO_NOTHING;
    }
    switch (s->step) {
    case SB_SETUP_TRYING:
        return sb_setup_on_join_failed(s, SB_SETUP_WHY_NO_ADDRESS, now);
    case SB_SETUP_CHECKING:
        /* The network works and is stored. Keep trying the backend; keep the
         * access point up so that another network can be chosen. */
        s->why = SB_SETUP_WHY_SERVER;
        enter(s, SB_SETUP_FAILED, idle_deadline(s, now));
        return SB_SETUP_DO_NOTHING;
    case SB_SETUP_JOIN_AP:
    case SB_SETUP_OPEN_PAGE:
    case SB_SETUP_FAILED:
        sb_setup_close(s);
        return SB_SETUP_DO_CLOSE;
    case SB_SETUP_OFF:
    case SB_SETUP_DONE:
    default:
        s->deadline = 0;
        return SB_SETUP_DO_NOTHING;
    }
}

/* Append text, putting a backslash before the characters the Wi-Fi QR format
 * gives a meaning to. */
static bool put(char *out, size_t cap, size_t *at, const char *text, bool escape)
{
    for (; *text != '\0'; text++) {
        if (escape && strchr("\\;,:\"", *text) != NULL) {
            if (*at + 1u >= cap) {
                return false;
            }
            out[(*at)++] = '\\';
        }
        if (*at + 1u >= cap) {
            return false;
        }
        out[(*at)++] = *text;
    }
    out[*at] = '\0';
    return true;
}

bool sb_setup_wifi_qr(const sb_setup_t *s, char *out, size_t cap)
{
    size_t at = 0;

    if (s == NULL || out == NULL || cap == 0u) {
        return false;
    }
    out[0] = '\0';
    if (!sb_setup_is_open(s)) {
        return false;
    }
    if (!put(out, cap, &at, "WIFI:T:WPA;S:", false) || !put(out, cap, &at, s->ap_ssid, true) ||
        !put(out, cap, &at, ";P:", false) || !put(out, cap, &at, s->ap_pass, true) ||
        !put(out, cap, &at, ";;", false)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

/* ---- the form ------------------------------------------------------- */

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Decode in[0..len) into out with a NUL. False if it does not fit, is not
 * well formed or holds a NUL or another control character. */
static bool decode(const char *in, size_t len, char *out, size_t cap)
{
    size_t n = 0;
    size_t i;

    for (i = 0; i < len; i++) {
        int c = (unsigned char)in[i];

        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            int hi;
            int lo;

            if (len - i < 3u) {
                return false;
            }
            hi = hex_value(in[i + 1u]);
            lo = hex_value(in[i + 2u]);
            if (hi < 0 || lo < 0) {
                return false;
            }
            c = hi * 16 + lo;
            i += 2u;
        }
        if (c < 0x20 || c == 0x7F || n + 1u >= cap) {
            return false;
        }
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return true;
}

static bool password_ok(const char *p)
{
    size_t len = strlen(p);
    size_t i;

    if (len == 0u) {
        return true;
    }
    if (len < 8u) {
        return false;
    }
    for (i = 0; i < len; i++) {
        if ((unsigned char)p[i] > 0x7Eu || (len == 64u && hex_value(p[i]) < 0)) {
            return false;
        }
    }
    return true;
}

static bool token_ok(const char *want, const char *got)
{
    uint8_t diff = 0;
    size_t i;

    if (strlen(got) != SB_SETUP_TOKEN_CHARS) {
        return false;
    }
    for (i = 0; i < SB_SETUP_TOKEN_CHARS; i++) {
        diff = (uint8_t)(diff | ((uint8_t)want[i] ^ (uint8_t)got[i]));
    }
    return diff == 0u;
}

bool sb_setup_parse_form(const sb_setup_t *s, const char *body, size_t len, sb_setup_form_t *out)
{
    char token[SB_SETUP_TOKEN_CHARS + 2u] = "";
    bool have_s = false;
    bool have_p = false;
    bool have_k = false;
    bool ok = true;
    size_t at = 0;

    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (s == NULL || body == NULL || len > SB_SETUP_FORM_MAX || !sb_setup_is_open(s)) {
        return false;
    }
    while (ok && at < len) {
        size_t end = at;
        const char *value;
        size_t value_len;

        while (end < len && body[end] != '&') {
            end++;
        }
        if (end - at < 2u || body[at + 1u] != '=') {
            /* Not one of ours: a form from elsewhere. */
            ok = false;
            break;
        }
        value = body + at + 2u;
        value_len = end - at - 2u;
        if (body[at] == 's' && !have_s) {
            have_s = true;
            ok = decode(value, value_len, out->ssid, sizeof out->ssid);
        } else if (body[at] == 'p' && !have_p) {
            have_p = true;
            ok = decode(value, value_len, out->pass, sizeof out->pass);
        } else if (body[at] == 'k' && !have_k) {
            have_k = true;
            ok = decode(value, value_len, token, sizeof token);
        } else {
            ok = false;
        }
        at = end + 1u;
    }
    ok = ok && have_s && have_p && have_k && token_ok(s->token, token) &&
         out->ssid[0] != '\0' && password_ok(out->pass);
    if (!ok) {
        wipe(out, sizeof *out);
    }
    return ok;
}

const char *sb_setup_why_text(sb_setup_why_t why)
{
    switch (why) {
    case SB_SETUP_WHY_NOT_FOUND: return "Network not found";
    case SB_SETUP_WHY_PASSWORD: return "Wrong Wi-Fi password";
    case SB_SETUP_WHY_NO_ADDRESS: return "Could not join the network";
    case SB_SETUP_WHY_SERVER: return "Wi-Fi joined, no server yet";
    case SB_SETUP_WHY_NONE:
    default: return "";
    }
}
