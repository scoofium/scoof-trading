#pragma once

#include <cstddef>

namespace scoof::indicator {
    // What was liquidated of an instrument within a window, by the side of the positions: longs
    // are closed by forced selling, which hits the bid; shorts by forced buying, which lifts the
    // ask. Sizes in the base currency.
    struct LiquidationFlowValue final {
        double longs = 0.0;
        std::size_t long_count = 0;
        double shorts = 0.0;
        std::size_t short_count = 0;

        friend constexpr bool operator==(const LiquidationFlowValue&, const LiquidationFlowValue&) noexcept = default;
    };
}
