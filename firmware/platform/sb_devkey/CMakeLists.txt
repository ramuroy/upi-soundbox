# HMAC-SHA256: under the device key (eFuse peripheral) and under a key in RAM.
idf_component_register(SRCS "sb_devkey.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lockdown
                       PRIV_REQUIRES sb_board sb_store bootloader_support efuse esp_security
                                     mbedtls log)
