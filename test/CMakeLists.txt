add_executable(phone_tests
  version_test.cpp
  hal_net_types_test.cpp
  hal_storage_test.cpp
  hal_wifi_test.cpp
  hal_misc_test.cpp)
target_link_libraries(phone_tests PRIVATE phone_core phone_hal GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(phone_tests)
