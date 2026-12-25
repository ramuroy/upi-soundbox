# upi-soundbox firmware: the ESP-IDF project (ESP32-S3-WROOM-1-N16).
#
#   components/  hardware-free logic, also compiled and tested on a PC
#   platform/    ESP-IDF code: drivers, network, storage, updates
#   main/        start-up and the application task
#
# Use build.sh rather than idf.py directly: it picks the configuration.
cmake_minimum_required(VERSION 3.22)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/platform")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(upi-soundbox)
