#pragma once

#include <cstdint>
#include <limits>

namespace scoof {
    // The precision of a Fixed whose precision is only known at run time, carried with the value.
    // Inline rather than static, so every translation unit shares one entity (one definition rule).
    inline constexpr std::uint8_t DYNAMIC_PRECISION = std::numeric_limits<std::uint8_t>::max();
}