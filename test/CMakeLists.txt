add_executable(phone_tests version_test.cpp)
target_link_libraries(phone_tests PRIVATE phone_core GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(phone_tests)
