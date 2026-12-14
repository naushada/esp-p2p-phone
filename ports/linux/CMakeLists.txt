# Linux port: real filesystem, inotify and the system clock. Built only on Linux
# (container and host-side tools); the ESP32 port lives in ports/esp32.
add_library(phone_linux STATIC
  posix_storage.cpp
  inotify_file_watcher.cpp
  udp_socket.cpp
  fd_line_channel.cpp
  multicast_socket.cpp
  emulation/air_messages.cpp
  emulation/loopback_air.cpp
  emulation/air_mux.cpp
  emulation/emulated_wifi.cpp
  emulation/udp_multicast_air.cpp
  emulation/command_runner.cpp
  emulation/emulated_net_if.cpp)
target_include_directories(phone_linux PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(phone_linux PUBLIC phone_hal)

add_executable(phone-config-check tools/phone_config_check.cpp)
target_link_libraries(phone-config-check PRIVATE phone_core phone_linux)

add_executable(phone-node tools/phone_node.cpp)
target_link_libraries(phone-node PRIVATE phone_core phone_linux phone_ui)
