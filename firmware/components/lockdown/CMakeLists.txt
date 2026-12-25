# lockdown: is this release device protected as it must be? Pure logic: the
# eFuses are read by platform/sb_devkey.
idf_component_register(SRCS "src/sb_lockdown.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
