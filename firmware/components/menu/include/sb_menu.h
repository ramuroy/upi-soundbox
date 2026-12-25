/*
 * sb_menu.h - the menu (docs/architecture.md section 6.3: volume, language,
 * Wi-Fi set-up, device information).
 *
 * The keypad has no arrow keys. Entries are chosen by their number; on the
 * volume page 2 is louder and 8 is quieter, as on a phone's keypad. Cancel
 * goes back one page, Menu closes. Without a key for SB_MENU_IDLE_MS the menu
 * closes by itself, so the amount screen is never left hidden.
 *
 * Language. The server sends one (cfg.lang). The menu can keep that ("shop
 * setting") or choose another for this device; the choice is stored.
 */
#ifndef SB_MENU_H
#define SB_MENU_H

#include "sb_key.h"
#include "sb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_MENU_IDLE_MS 30000u
#define SB_MENU_VOLUME_STEP 10u
#define SB_MENU_VOLUME_MIN 10u /* a soundbox that can be silenced is not one */
#define SB_MENU_VOLUME_MAX 100u
#define SB_MENU_VOLUME_DEFAULT 80u

typedef enum {
    SB_MENU_LANG_SHOP = 0, /* what the server says */
    SB_MENU_LANG_EN,
    SB_MENU_LANG_HI,
    SB_MENU_LANG_EN_HI,
    SB_MENU_LANG_COUNT
} sb_menu_lang_t;

typedef enum {
    SB_MENU_CLOSED = 0,
    SB_MENU_TOP,
    SB_MENU_VOLUME,
    SB_MENU_LANGUAGE,
    SB_MENU_WIFI,   /* "open Wi-Fi set-up?" */
    SB_MENU_INFO,
    SB_MENU_UPDATE  /* "install the update now?" */
} sb_menu_page_t;

/* What the caller must do after a key. Anything but NOTHING needs a redraw. */
typedef enum {
    SB_MENU_DO_NOTHING = 0,
    SB_MENU_DO_REDRAW,
    SB_MENU_DO_CLOSE,
    SB_MENU_DO_VOLUME,   /* store volume_pct, apply it, play a short sound */
    SB_MENU_DO_LANGUAGE, /* store lang */
    SB_MENU_DO_SETUP,    /* open Wi-Fi set-up; the menu has closed */
    SB_MENU_DO_UPDATE    /* install the update; the menu has closed */
} sb_menu_do_t;

typedef struct {
    sb_menu_page_t page;
    uint8_t volume_pct;
    sb_menu_lang_t lang;
    bool update_ready; /* set by the caller: page 5 exists */
    sb_ms_t deadline;
} sb_menu_t;

/* Closed. Values out of range are replaced by the defaults. */
void sb_menu_init(sb_menu_t *m, uint8_t volume_pct, uint8_t lang);

void sb_menu_open(sb_menu_t *m, sb_ms_t now);
void sb_menu_close(sb_menu_t *m);
bool sb_menu_is_open(const sb_menu_t *m);

sb_menu_do_t sb_menu_on_key(sb_menu_t *m, sb_key_t key, sb_ms_t now);
sb_menu_do_t sb_menu_tick(sb_menu_t *m, sb_ms_t now);

/* The language to speak: the choice, or the shop's. */
sb_lang_mode_t sb_menu_lang_mode(const sb_menu_t *m, sb_lang_mode_t shop);

const char *sb_menu_lang_text(sb_menu_lang_t lang);

#ifdef __cplusplus
}
#endif

#endif /* SB_MENU_H */
