# Everything the device keeps in NVS.
idf_component_register(SRCS "sb_store.c"
                       INCLUDE_DIRS "include"
                       REQUIRES setup update common
                       PRIV_REQUIRES nvs_flash nvs_sec_provider mbedtls log)
