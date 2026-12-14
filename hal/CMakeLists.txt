# Hardware abstraction layer: interfaces plus in-memory fakes used by host tests
# and the container rig. Real implementations live under ports/.
add_library(phone_hal STATIC
  net_types.cpp
  fakes/fake_storage.cpp
  fakes/fake_wifi.cpp
  fakes/fake_audio.cpp
  fakes/fake_datagram.cpp
  fakes/fake_line_channel.cpp
  thread_line_channel.cpp)
target_include_directories(phone_hal PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_features(phone_hal PUBLIC cxx_std_20)
