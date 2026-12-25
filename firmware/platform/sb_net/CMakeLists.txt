# The network: Wi-Fi (sb_net_wifi.c), or QEMU's emulated Ethernet in its place
# (sb_net_qemu.c), and the web page of the Wi-Fi set-up (sb_portal.c).
if(CONFIG_SB_BUILD_QEMU)
    set(link "sb_net_qemu.c")
else()
    set(link "sb_net_wifi.c")
endif()
idf_component_register(SRCS "${link}" "sb_portal.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "."
                       REQUIRES setup
                       PRIV_REQUIRES sb_board esp_wifi esp_eth esp_netif esp_event
                                     esp_http_server esp_timer mbedtls log)
