/* sb_menu.c - see sb_menu.h. */
#include "sb_menu.h"

#include <string.h>

void sb_menu_init(sb_menu_t *m, uint8_t volume_pct, uint8_t lang)
{
    if (m == NULL) {
        return;
    }
    memset(m, 0, sizeof *m);
    m->volume_pct = volume_pct >= SB_MENU_VOLUME_MIN && volume_pct <= SB_MENU_VOLUME_MAX
                        ? volume_pct
                        : (uint8_t)SB_MENU_VOLUME_DEFAULT;
    m->lang = lang < (uint8_t)SB_MENU_LANG_COUNT ? (sb_menu_lang_t)lang : SB_MENU_LANG_SHOP;
}

static sb_menu_do_t go(sb_menu_t *m, sb_menu_page_t page)
{
    m->page = page;
    return page == SB_MENU_CLOSED ? SB_MENU_DO_CLOSE : SB_MENU_DO_REDRAW;
}

void sb_menu_open(sb_menu_t *m, sb_ms_t now)
{
    m->page = SB_MENU_TOP;
    m->deadline = now + SB_MENU_IDLE_MS;
}

void sb_menu_close(sb_menu_t *m)
{
    m->page = SB_MENU_CLOSED;
}

bool sb_menu_is_open(const sb_menu_t *m)
{
    return m->page != SB_MENU_CLOSED;
}

static sb_menu_do_t top_key(sb_menu_t *m, sb_key_t key)
{
    switch (key) {
    case SB_KEY_1: return go(m, SB_MENU_VOLUME);
    case SB_KEY_2: return go(m, SB_MENU_LANGUAGE);
    case SB_KEY_3: return go(m, SB_MENU_WIFI);
    case SB_KEY_4: return go(m, SB_MENU_INFO);
    case SB_KEY_5: return m->update_ready ? go(m, SB_MENU_UPDATE) : SB_MENU_DO_NOTHING;
    default: return SB_MENU_DO_NOTHING;
    }
}

static sb_menu_do_t volume_key(sb_menu_t *m, sb_key_t key)
{
    uint8_t v = m->volume_pct;

    if (key == SB_KEY_2 && v < SB_MENU_VOLUME_MAX) {
        v = v + SB_MENU_VOLUME_STEP > SB_MENU_VOLUME_MAX ? (uint8_t)SB_MENU_VOLUME_MAX
                                                        : (uint8_t)(v + SB_MENU_VOLUME_STEP);
    } else if (key == SB_KEY_8 && v > SB_MENU_VOLUME_MIN) {
        v = v < SB_MENU_VOLUME_MIN + SB_MENU_VOLUME_STEP ? (uint8_t)SB_MENU_VOLUME_MIN
                                                        : (uint8_t)(v - SB_MENU_VOLUME_STEP);
    } else if (key != SB_KEY_2 && key != SB_KEY_8) {
        return key == SB_KEY_ENTER ? go(m, SB_MENU_TOP) : SB_MENU_DO_NOTHING;
    }
    m->volume_pct = v;
    return SB_MENU_DO_VOLUME; /* also at the ends: the sound says "still here" */
}

sb_menu_do_t sb_menu_on_key(sb_menu_t *m, sb_key_t key, sb_ms_t now)
{
    int digit;

    if (!sb_menu_is_open(m) || key == SB_KEY_NONE) {
        return SB_MENU_DO_NOTHING;
    }
    m->deadline = now + SB_MENU_IDLE_MS;
    if (key == SB_KEY_MENU) {
        return go(m, SB_MENU_CLOSED);
    }
    if (key == SB_KEY_CANCEL) {
        return go(m, m->page == SB_MENU_TOP ? SB_MENU_CLOSED : SB_MENU_TOP);
    }
    switch (m->page) {
    case SB_MENU_TOP:
        return top_key(m, key);
    case SB_MENU_VOLUME:
        return volume_key(m, key);
    case SB_MENU_LANGUAGE:
        digit = sb_key_digit(key);
        if (digit >= 1 && digit <= (int)SB_MENU_LANG_COUNT) {
            m->lang = (sb_menu_lang_t)(digit - 1);
            return SB_MENU_DO_LANGUAGE;
        }
        return key == SB_KEY_ENTER ? go(m, SB_MENU_TOP) : SB_MENU_DO_NOTHING;
    case SB_MENU_WIFI:
        if (key == SB_KEY_ENTER) {
            m->page = SB_MENU_CLOSED;
            return SB_MENU_DO_SETUP;
        }
        return SB_MENU_DO_NOTHING;
    case SB_MENU_UPDATE:
        if (key == SB_KEY_ENTER) {
            m->page = SB_MENU_CLOSED;
            return m->update_ready ? SB_MENU_DO_UPDATE : SB_MENU_DO_CLOSE;
        }
        return SB_MENU_DO_NOTHING;
    case SB_MENU_INFO:
        return key == SB_KEY_ENTER ? go(m, SB_MENU_TOP) : SB_MENU_DO_NOTHING;
    case SB_MENU_CLOSED:
    default:
        return SB_MENU_DO_NOTHING;
    }
}

sb_menu_do_t sb_menu_tick(sb_menu_t *m, sb_ms_t now)
{
    if (sb_menu_is_open(m) && now >= m->deadline) {
        return go(m, SB_MENU_CLOSED);
    }
    return SB_MENU_DO_NOTHING;
}

sb_lang_mode_t sb_menu_lang_mode(const sb_menu_t *m, sb_lang_mode_t shop)
{
    switch (m->lang) {
    case SB_MENU_LANG_EN: return SB_LANG_MODE_EN;
    case SB_MENU_LANG_HI: return SB_LANG_MODE_HI;
    case SB_MENU_LANG_EN_HI: return SB_LANG_MODE_EN_HI;
    case SB_MENU_LANG_SHOP:
    case SB_MENU_LANG_COUNT:
    default: return shop;
    }
}

const char *sb_menu_lang_text(sb_menu_lang_t lang)
{
    switch (lang) {
    case SB_MENU_LANG_SHOP: return "Shop setting";
    case SB_MENU_LANG_EN: return "English";
    case SB_MENU_LANG_HI: return "Hindi";
    case SB_MENU_LANG_EN_HI: return "English + Hindi";
    case SB_MENU_LANG_COUNT:
    default: return "";
    }
}
