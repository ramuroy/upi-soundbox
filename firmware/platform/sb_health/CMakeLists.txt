# Watchdogs, the reason for the last start, and what a status report says.
idf_component_register(SRCS "sb_health.c"
                       INCLUDE_DIRS "include"
                       REQUIRES link
                       PRIV_REQUIRES esp_system esp_hal_wdt heap log)
