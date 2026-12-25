# The WebSocket of the device link, over TLS only.
idf_component_register(SRCS "sb_ws.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES wsmsg link sb_trust espressif__esp_websocket_client esp_timer log)
