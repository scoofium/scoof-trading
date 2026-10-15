#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    enum class ComponentState: std::uint8_t {
        Ready,
        Running,
        Stopped,
    };

    // Its name, for logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const ComponentState state) noexcept {
        switch (state) {
            case ComponentState::Ready:   return "ready";
            case ComponentState::Running: return "running";
            case ComponentState::Stopped: return "stopped";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::ComponentState>: scoof::NameFormatter<scoof::ComponentState> {};
