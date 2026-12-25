# The panel: ST7789VI over SPI, drawn in strips from an sb_ui screen, and the
# backlight. In QEMU, which has no SPI, the text of each screen is logged.
idf_component_register(SRCS "sb_screen.c" "sb_panel.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "."
                       REQUIRES ui
                       PRIV_REQUIRES sb_board sb_health esp_driver_spi esp_driver_gpio
                                     esp_driver_ledc heap log)
