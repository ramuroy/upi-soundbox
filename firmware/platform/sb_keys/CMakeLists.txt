# The keypad's pins and its 1 ms scan task. In QEMU: keys from the serial port.
idf_component_register(SRCS "sb_keys.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common
                       PRIV_REQUIRES keypad chord sb_board sb_health esp_driver_gpio esp_driver_uart
                                     esp_timer esp_rom log)
