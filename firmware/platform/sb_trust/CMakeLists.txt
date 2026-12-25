# The certificate authorities the device accepts, compiled in. The QEMU build
# trusts a local test authority INSTEAD (never as well), so that no build has
# a path without TLS and no real build knows the test authority.
if(CONFIG_SB_BUILD_QEMU)
    set(roots "${CMAKE_CURRENT_LIST_DIR}/../../local/qemu/ca.pem")
else()
    set(roots "${CMAKE_CURRENT_LIST_DIR}/../../certs/roots.pem")
endif()
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    if(NOT EXISTS "${roots}")
        message(FATAL_ERROR "${roots} is missing. For the QEMU build run: python3 qemu/run.py certs")
    endif()
    configure_file("${roots}" "${CMAKE_CURRENT_BINARY_DIR}/trust_roots.pem" COPYONLY)
endif()
idf_component_register(SRCS "sb_trust.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common
                       PRIV_REQUIRES clock mbedtls log)
target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_BINARY_DIR}/trust_roots.pem" TEXT)
