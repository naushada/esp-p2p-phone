add_executable(phone_tests
  version_test.cpp
  hal_net_types_test.cpp
  hal_storage_test.cpp
  hal_wifi_test.cpp
  wifi_channels_test.cpp
  sip_trace_test.cpp
  text_screen_test.cpp
  touch_input_test.cpp
  ../ports/esp32/components/phone/esp/text_screen.cpp
  hal_misc_test.cpp
  config_value_test.cpp
  config_lua_test.cpp
  config_parse_test.cpp
  config_loader_test.cpp
  config_diff_test.cpp
  config_bus_test.cpp
  config_manager_test.cpp
  subnet_selector_test.cpp
  role_controller_test.cpp
  role_election_sim_test.cpp
  sip_message_test.cpp
  sip_ua_test.cpp
  g711_test.cpp
  rtp_packet_test.cpp
  jitter_buffer_test.cpp
  ring_tone_test.cpp
  volume_test.cpp
  call_manager_test.cpp
  line_protocol_test.cpp
  control_server_test.cpp
  polling_file_watcher_test.cpp
  thread_line_channel_test.cpp
  boot_guard_test.cpp
  secrets_test.cpp
  provisioning_test.cpp
  identity_test.cpp
  remote_ui_test.cpp
  peer_directory_test.cpp
  conference_bridge_test.cpp
  dns_message_test.cpp
  mdns_node_test.cpp
  status_model_test.cpp
  ui_controller_test.cpp)
target_link_libraries(phone_tests PRIVATE phone_ui phone_core phone_hal Threads::Threads GTest::gtest_main)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(phone_tests PRIVATE linux_ports_test.cpp air_messages_test.cpp emulated_wifi_test.cpp udp_multicast_air_test.cpp emulated_net_if_test.cpp)
  target_link_libraries(phone_tests PRIVATE phone_linux)
endif()

include(GoogleTest)
gtest_discover_tests(phone_tests)
