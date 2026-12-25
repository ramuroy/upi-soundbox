/* test_menu.c - the menu's pages. */
#include "sb_menu.h"
#include "sb_test.h"

static sb_menu_t m;

static sb_menu_do_t key(sb_key_t k)
{
    return sb_menu_on_key(&m, k, 1000);
}

SB_TEST(stored_values_are_checked)
{
    sb_menu_init(&m, 50, SB_MENU_LANG_HI);
    SB_CHECK_EQ_U(m.volume_pct, 50);
    SB_CHECK_EQ_I(m.lang, SB_MENU_LANG_HI);
    sb_menu_init(&m, 0, 77);
    SB_CHECK_EQ_U(m.volume_pct, SB_MENU_VOLUME_DEFAULT);
    SB_CHECK_EQ_I(m.lang, SB_MENU_LANG_SHOP);
    sb_menu_init(&m, 101, 0);
    SB_CHECK_EQ_U(m.volume_pct, SB_MENU_VOLUME_DEFAULT);
    SB_CHECK(!sb_menu_is_open(&m));
    SB_CHECK_EQ_I(key(SB_KEY_1), SB_MENU_DO_NOTHING);
}

SB_TEST(volume)
{
    unsigned i;

    sb_menu_init(&m, 80, 0);
    sb_menu_open(&m, 0);
    SB_CHECK_EQ_I(key(SB_KEY_1), SB_MENU_DO_REDRAW);
    SB_CHECK_EQ_I(m.page, SB_MENU_VOLUME);
    for (i = 0; i < 5u; i++) {
        SB_CHECK_EQ_I(key(SB_KEY_2), SB_MENU_DO_VOLUME);
    }
    SB_CHECK_EQ_U(m.volume_pct, 100);
    for (i = 0; i < 20u; i++) {
        SB_CHECK_EQ_I(key(SB_KEY_8), SB_MENU_DO_VOLUME);
    }
    SB_CHECK_EQ_U(m.volume_pct, 10);
    m.volume_pct = 15;
    (void)key(SB_KEY_8);
    SB_CHECK_EQ_U(m.volume_pct, 10);
    m.volume_pct = 95;
    (void)key(SB_KEY_2);
    SB_CHECK_EQ_U(m.volume_pct, 100);
    SB_CHECK_EQ_I(key(SB_KEY_5), SB_MENU_DO_NOTHING);
    SB_CHECK_EQ_I(key(SB_KEY_ENTER), SB_MENU_DO_REDRAW);
    SB_CHECK_EQ_I(m.page, SB_MENU_TOP);
}

SB_TEST(language)
{
    sb_menu_init(&m, 80, 0);
    sb_menu_open(&m, 0);
    (void)key(SB_KEY_2);
    SB_CHECK_EQ_I(sb_menu_lang_mode(&m, SB_LANG_MODE_HI), SB_LANG_MODE_HI);
    SB_CHECK_EQ_I(key(SB_KEY_2), SB_MENU_DO_LANGUAGE);
    SB_CHECK_EQ_I(sb_menu_lang_mode(&m, SB_LANG_MODE_HI), SB_LANG_MODE_EN);
    SB_CHECK_EQ_I(key(SB_KEY_3), SB_MENU_DO_LANGUAGE);
    SB_CHECK_EQ_I(sb_menu_lang_mode(&m, SB_LANG_MODE_EN), SB_LANG_MODE_HI);
    SB_CHECK_EQ_I(key(SB_KEY_4), SB_MENU_DO_LANGUAGE);
    SB_CHECK_EQ_I(sb_menu_lang_mode(&m, SB_LANG_MODE_EN), SB_LANG_MODE_EN_HI);
    SB_CHECK_EQ_I(key(SB_KEY_1), SB_MENU_DO_LANGUAGE);
    SB_CHECK_EQ_I(sb_menu_lang_mode(&m, SB_LANG_MODE_EN), SB_LANG_MODE_EN);
    SB_CHECK_EQ_I(key(SB_KEY_5), SB_MENU_DO_NOTHING);
    SB_CHECK_EQ_I(key(SB_KEY_0), SB_MENU_DO_NOTHING);
    SB_CHECK_EQ_I(m.lang, SB_MENU_LANG_SHOP);
}

SB_TEST(wifi_and_update_ask_first)
{
    sb_menu_init(&m, 80, 0);
    sb_menu_open(&m, 0);
    (void)key(SB_KEY_3);
    SB_CHECK_EQ_I(key(SB_KEY_3), SB_MENU_DO_NOTHING);
    SB_CHECK_EQ_I(key(SB_KEY_ENTER), SB_MENU_DO_SETUP);
    SB_CHECK(!sb_menu_is_open(&m));
    sb_menu_open(&m, 0);
    SB_CHECK_EQ_I(key(SB_KEY_5), SB_MENU_DO_NOTHING); /* no update */
    m.update_ready = true;
    SB_CHECK_EQ_I(key(SB_KEY_5), SB_MENU_DO_REDRAW);
    m.update_ready = false; /* withdrawn while the page was up */
    SB_CHECK_EQ_I(key(SB_KEY_ENTER), SB_MENU_DO_CLOSE);
    m.update_ready = true;
    sb_menu_open(&m, 0);
    (void)key(SB_KEY_5);
    SB_CHECK_EQ_I(key(SB_KEY_ENTER), SB_MENU_DO_UPDATE);
    SB_CHECK(!sb_menu_is_open(&m));
}

SB_TEST(leaving)
{
    sb_menu_init(&m, 80, 0);
    sb_menu_open(&m, 0);
    (void)key(SB_KEY_4);
    SB_CHECK_EQ_I(m.page, SB_MENU_INFO);
    SB_CHECK_EQ_I(key(SB_KEY_CANCEL), SB_MENU_DO_REDRAW);
    SB_CHECK_EQ_I(key(SB_KEY_CANCEL), SB_MENU_DO_CLOSE);
    sb_menu_open(&m, 0);
    (void)key(SB_KEY_4);
    SB_CHECK_EQ_I(key(SB_KEY_MENU), SB_MENU_DO_CLOSE);
    SB_CHECK(!sb_menu_is_open(&m));
    /* It closes by itself, counted from the last key. */
    sb_menu_open(&m, 5000);
    SB_CHECK_EQ_I(sb_menu_tick(&m, 5000 + SB_MENU_IDLE_MS - 1u), SB_MENU_DO_NOTHING);
    (void)sb_menu_on_key(&m, SB_KEY_9, 20000);
    SB_CHECK_EQ_I(sb_menu_tick(&m, 20000 + SB_MENU_IDLE_MS - 1u), SB_MENU_DO_NOTHING);
    SB_CHECK_EQ_I(sb_menu_tick(&m, 20000 + SB_MENU_IDLE_MS), SB_MENU_DO_CLOSE);
    SB_CHECK_EQ_I(sb_menu_tick(&m, UINT64_MAX), SB_MENU_DO_NOTHING);
}

int main(void)
{
    sb_test_begin("menu");
    SB_RUN(stored_values_are_checked);
    SB_RUN(volume);
    SB_RUN(language);
    SB_RUN(wifi_and_update_ask_first);
    SB_RUN(leaving);
    return sb_test_end();
}
