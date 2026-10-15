#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // Which way a position is open.
    enum class PositionSide: std::uint8_t {
        Flat,
        Long,
        Short,
    };

    // Its name, for reports, logs and the trades a backtest writes.
    [[nodiscard]]
    constexpr std::string_view to_string(const PositionSide side) noexcept {
        switch (side) {
            case PositionSide::Flat:  return "flat";
            case PositionSide::Long:  return "long";
            case PositionSide::Short: return "short";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::PositionSide>: scoof::NameFormatter<scoof::PositionSide> {};
