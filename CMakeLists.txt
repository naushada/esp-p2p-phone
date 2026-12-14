cmake_minimum_required(VERSION 3.20)
project(esp_p2p_phone VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PHONE_BUILD_TESTS "Build the GoogleTest unit tests" ON)

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

find_package(Lua 5.4 REQUIRED)
find_package(Threads REQUIRED)

add_subdirectory(hal)
add_subdirectory(core)
add_subdirectory(ui)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(ports/linux)
endif()

if(PHONE_BUILD_TESTS)
  enable_testing()
  find_package(GTest REQUIRED)
  add_subdirectory(test)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME config_check_shipped_defaults COMMAND phone-config-check ${CMAKE_SOURCE_DIR}/config/etc)
    add_test(NAME config_check_rejects_bad_file COMMAND phone-config-check ${CMAKE_SOURCE_DIR}/test/fixtures/bad-config)
    set_tests_properties(config_check_rejects_bad_file PROPERTIES WILL_FAIL TRUE)
  endif()
endif()
