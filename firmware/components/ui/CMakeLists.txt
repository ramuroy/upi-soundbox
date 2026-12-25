# ui: what is on the 240 x 320 screen (sb_ui: text lines, bands and the sale
# QR), drawn strip by strip, and the fonts (sb_font). Pure logic: SPI and the
# panel belong to platform/sb_display.
idf_component_register(SRCS "src/sb_ui.c" "src/sb_font.c" "src/sb_font_data.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common amount sale menu setup qrlayout power)
