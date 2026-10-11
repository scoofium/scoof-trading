#pragma once

#include <cstddef>
#include <limits>

namespace scoof {
    // The capacity of a CString that has none: an immutable string of any length, as
    // std::dynamic_extent is the extent of a std::span that has none. Fixed capacities stay
    // at or below 255, so every one of them is available.
    inline constexpr std::size_t DYN_SIZE = std::numeric_limits<std::size_t>::max();
}
