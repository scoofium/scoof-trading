#pragma once

#include "engine/indicator/AbsorptionSide.h"

namespace scoof::indicator {
    // Absorption on each side of the book. At the bid it is selling absorbed: aggressive
    // sellers hit the best bid, and it holds, which buyers standing there make it do. At the
    // ask it is buying absorbed, by sellers.
    struct AbsorptionValue final {
        AbsorptionSide bid;
        AbsorptionSide ask;

        friend constexpr bool operator==(const AbsorptionValue&, const AbsorptionValue&) noexcept = default;
    };
}
