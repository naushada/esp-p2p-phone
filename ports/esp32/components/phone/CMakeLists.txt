# The portable core, the UI module and the ESP-IDF port, as one IDF component.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../..)
file(GLOB CORE_SOURCES ${ROOT}/core/*/*.cpp)
file(GLOB UI_SOURCES ${ROOT}/ui/*.cpp)
file(GLOB ESP_SOURCES ${CMAKE_CURRENT_LIST_DIR}/esp/*.cpp)
set(HAL_SOURCES ${ROOT}/hal/net_types.cpp ${ROOT}/hal/thread_line_channel.cpp)
set(POSIX_SOURCES ${ROOT}/ports/linux/udp_socket.cpp ${ROOT}/ports/linux/multicast_socket.cpp)

idf_component_register(
  SRCS ${CORE_SOURCES} ${UI_SOURCES} ${HAL_SOURCES} ${POSIX_SOURCES} ${ESP_SOURCES}
  INCLUDE_DIRS esp ${ROOT} ${ROOT}/core ${ROOT}/ports/linux
  REQUIRES lua esp_wifi esp_netif esp_event esp_timer esp_lcd driver esp_adc spiffs nvs_flash lwip log)
