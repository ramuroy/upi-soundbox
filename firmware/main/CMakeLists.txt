# The application: start-up (main.c), the application task that owns the
# link, the sale, the menu, the set-up and the update rules (app.c), and the
# clock (wall_clock.c).
idf_component_register(SRCS "main.c" "app.c" "wall_clock.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES announce clock link lockdown sale menu setup update ui sound power
                                     sb_board sb_store sb_devkey sb_ws sb_net sb_health sb_screen
                                     sb_speaker sb_keys sb_source sb_ota
                                     app_update esp_app_format esp_netif esp_timer log)
