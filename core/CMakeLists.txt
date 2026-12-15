# Portable core: no OS or SDK headers allowed here (Lua is a vendored-style
# dependency, not an OS API).
add_library(phone_core STATIC
  call/media_session.cpp
  call/call_manager.cpp
  call/conference_bridge.cpp
  net/peer_directory.cpp
  common/version.cpp
  control/line_protocol.cpp
  control/control_server.cpp
  config/value.cpp
  config/lua_loader.cpp
  config/config.cpp
  config/config_loader.cpp
  config/config_diff.cpp
  config/config_bus.cpp
  config/config_manager.cpp
  config/polling_file_watcher.cpp
  mdns/dns_message.cpp
  mdns/mdns_node.cpp
  net/subnet_selector.cpp
  net/wifi_channels.cpp
  media/g711.cpp
  media/rtp_packet.cpp
  media/jitter_buffer.cpp
  media/ring_tone.cpp
  media/volume.cpp
  role/role_controller.cpp
  system/boot_guard.cpp
  system/identity.cpp
  system/secrets.cpp
  sip/sip_message.cpp
  sip/sip_trace.cpp
  sip/sdp.cpp
  sip/user_agent.cpp)
target_include_directories(phone_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(phone_core SYSTEM PRIVATE ${LUA_INCLUDE_DIR})
target_link_libraries(phone_core PUBLIC phone_hal PRIVATE ${LUA_LIBRARIES})
target_compile_features(phone_core PUBLIC cxx_std_20)
