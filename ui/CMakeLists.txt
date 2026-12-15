# UI module: buttons, status screen, battery policy. Talks to the core only through
# LineChannel; it shares the protocol header (core/control/line_protocol.h) and config types.
add_library(phone_ui STATIC
  remote_ui.cpp
  status_model.cpp
  touch_input.cpp
  ui_controller.cpp)
target_include_directories(phone_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(phone_ui PUBLIC phone_core phone_hal)
target_compile_features(phone_ui PUBLIC cxx_std_20)
