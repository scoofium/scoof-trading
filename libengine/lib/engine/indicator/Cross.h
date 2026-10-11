#pragma once

#include <cstdint>

namespace scoof::indicator {
    // Which way one series crossed another.
    enum class Cross: std::uint8_t {
        Above, // the first went from below the second to above it
        Below, // the first went from above the second to below it
    };
}
