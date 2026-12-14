# Portable core: no OS or SDK headers allowed here.
add_library(phone_core STATIC common/version.cpp)
target_include_directories(phone_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(phone_core PUBLIC cxx_std_20)
