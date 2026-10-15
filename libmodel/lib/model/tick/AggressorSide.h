#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // Which side took liquidity in a trade: a buyer lifting an ask, or a seller hitting a bid.
    enum class AggressorSide: std::uint8_t {
        NoAggressor,
        Buyer,
        Seller,
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const AggressorSide side) noexcept {
        switch (side) {
            case AggressorSide::NoAggressor: return "none";
            case AggressorSide::Buyer:       return "buyer";
            case AggressorSide::Seller:      return "seller";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::AggressorSide>: scoof::NameFormatter<scoof::AggressorSide> {};
