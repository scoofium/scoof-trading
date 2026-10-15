#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // Whether a fill added liquidity to the book or took it, which venues charge differently.
    enum class LiquiditySide: std::uint8_t {
        Maker, // the order was resting in the book
        Taker, // the order traded against one resting there
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const LiquiditySide side) noexcept {
        switch (side) {
            case LiquiditySide::Maker: return "maker";
            case LiquiditySide::Taker: return "taker";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::LiquiditySide>: scoof::NameFormatter<scoof::LiquiditySide> {};
