# menu: the Menu key's pages (volume, language, Wi-Fi, device information,
# firmware update) as a small state machine. Pure logic.
idf_component_register(SRCS "src/sb_menu.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
