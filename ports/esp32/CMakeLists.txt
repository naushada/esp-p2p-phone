# ESP32-WROOM-32 firmware for the P2P SIP phone (Phase 10). Build with scripts/build-esp32.sh
# (container) so the toolchain never touches the host.
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp_p2p_phone)

# Read-only config image (config/etc) flashed into the "rofs" partition.
spiffs_create_partition_image(rofs ${CMAKE_CURRENT_LIST_DIR}/../../config/etc FLASH_IN_PROJECT)
