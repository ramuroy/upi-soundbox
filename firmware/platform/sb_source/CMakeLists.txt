# What the USB-C source offers: the two CC pins through the ADC, sb_power's
# decision, and the limits applied to backlight, volume and Wi-Fi.
idf_component_register(SRCS "sb_source.c"
                       INCLUDE_DIRS "include"
                       REQUIRES power
                       PRIV_REQUIRES sb_board sb_health sb_screen sb_speaker sb_net esp_adc
                                     esp_timer log)
