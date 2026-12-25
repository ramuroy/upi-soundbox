# The speaker: MAX98357A on I2S, and the voice pack read from flash.
idf_component_register(SRCS "sb_speaker.c"
                       INCLUDE_DIRS "include"
                       REQUIRES announce sale sound voice
                       PRIV_REQUIRES sb_board sb_health sb_devkey esp_driver_i2s esp_driver_gpio
                                     esp_partition log)
