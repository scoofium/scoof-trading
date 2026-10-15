#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // How far the risk engine lets trading go, from the least strict to the most: each state
    // denies what the one before it allows, and more.
    enum class TradingState: std::uint8_t {
        Active,   // orders within the limits pass
        Reducing, // only orders that reduce a position pass
        Halted,   // no order passes; cancels still do
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const TradingState state) noexcept {
        switch (state) {
            case TradingState::Active:   return "active";
            case TradingState::Reducing: return "reducing";
            case TradingState::Halted:   return "halted";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::TradingState>: scoof::NameFormatter<scoof::TradingState> {};
