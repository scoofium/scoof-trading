#pragma once

#include <cstdint>

namespace scoof {
    enum class ComponentState: std::uint8_t {
        Ready,
        Running,
        Stopped,
    };
}
