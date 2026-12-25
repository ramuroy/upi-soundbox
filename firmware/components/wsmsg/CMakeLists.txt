# wsmsg: puts WebSocket messages back together from the pieces a transport
# hands over (parts of a frame, continuation frames), with a size limit.
idf_component_register(SRCS "src/sb_wsmsg.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
