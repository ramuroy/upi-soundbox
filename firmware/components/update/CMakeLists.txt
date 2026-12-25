# update: when a firmware update may be installed, what is remembered over
# the restart, and what is reported (docs/architecture.md section 6.6). Pure
# logic: the download and the flash belong to platform/sb_ota.
idf_component_register(SRCS "src/sb_update.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)
