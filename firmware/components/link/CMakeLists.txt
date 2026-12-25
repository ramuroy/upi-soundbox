# link: the device side of docs/protocol.md as a transport-independent state
# machine (sb_link), and the strict JSON reader and writer it uses (sb_json).
idf_component_register(SRCS "src/sb_link.c" "src/sb_json.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
