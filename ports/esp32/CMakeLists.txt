# ESP32-WROOM-32 firmware for the P2P SIP phone (Phase 10). Build with scripts/build-esp32.sh
# (container) so the toolchain never touches the host.
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)
# Build identity "<version>-<flavor>.<build>+<commit>" (scripts/build-esp32.sh): shown at boot and kept in
# the image's app descriptor. ESP-IDF limits the field to 31 characters.
if(DEFINED ENV{P2P_BUILD_ID})
  set(PROJECT_VER "$ENV{P2P_BUILD_ID}")
endif()
add_compile_definitions(P2P_FLAVOR="$ENV{P2P_FLAVOR}")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp_p2p_phone)

# Read-only config image (config/etc) flashed into the "rofs" partition.
spiffs_create_partition_image(rofs ${CMAKE_CURRENT_LIST_DIR}/../../config/etc FLASH_IN_PROJECT)
