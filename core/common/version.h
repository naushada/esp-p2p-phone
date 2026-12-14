// ---------------------------------------------------------------------------
// File:        core/common/version.h
// Created:     2026-12-14
// Description: Library version string (semantic version) shared by the host build and the
//              firmware.
// ---------------------------------------------------------------------------
#pragma once
#include <string_view>

namespace phone {

// Firmware/host library version. Keep in step with project() in CMakeLists.txt.
std::string_view version() noexcept;

}  // namespace phone
