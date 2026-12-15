#pragma once

#include <string_view>

namespace tableur {

// Version of the engine library. Kept in step with the project version in CMakeLists.txt.
inline constexpr std::string_view kEngineVersion = "0.1.0";

// Returns the engine version string, for example "0.1.0".
std::string_view engineVersion() noexcept;

}  // namespace tableur
