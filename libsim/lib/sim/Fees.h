#pragma once

#include <cstdint>

namespace scoof::sim {
    // What a venue charges, in millionths of a fill's notional: 550 is 0.055%. Below zero is a
    // rebate.
    struct Fees final {
        std::int64_t maker_ppm = 0;
        std::int64_t taker_ppm = 0;
    };
}
