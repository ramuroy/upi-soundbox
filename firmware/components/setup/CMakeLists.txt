# setup: Wi-Fi set-up in the shop (decision UP-022): the Wi-Fi QR text, the
# set-up page, the form it sends back, and the order of the steps. Pure
# logic: the access point and the web server belong to platform/sb_net.
idf_component_register(SRCS "src/sb_setup.c" "src/sb_setup_page.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
