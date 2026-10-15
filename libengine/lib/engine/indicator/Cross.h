#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::indicator {
    // Which way one series crossed another.
    enum class Cross: std::uint8_t {
        Above, // the first went from below the second to above it
        Below, // the first went from above the second to below it
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const Cross cross) noexcept {
        switch (cross) {
            case Cross::Above: return "above";
            case Cross::Below: return "below";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::indicator::Cross>: scoof::NameFormatter<scoof::indicator::Cross> {};
