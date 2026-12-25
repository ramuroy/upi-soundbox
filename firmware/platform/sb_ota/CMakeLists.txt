# Firmware updates: download over HTTPS, check, write the other slot.
idf_component_register(SRCS "sb_ota.c"
                       INCLUDE_DIRS "include"
                       REQUIRES update
                       PRIV_REQUIRES sb_trust app_update esp_app_format efuse esp_http_client esp_partition mbedtls log)
