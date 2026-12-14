#pragma once
#include <string_view>

namespace phone {

// Firmware/host library version. Keep in step with project() in CMakeLists.txt.
std::string_view version() noexcept;

}  // namespace phone
