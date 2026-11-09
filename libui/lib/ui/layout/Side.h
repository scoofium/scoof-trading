#pragma once

#include <cstdint>

namespace scoof::ui {
    // An edge of a window, or of a dockspace.
    enum class Side: std::uint8_t { left, right, top, bottom };
}
