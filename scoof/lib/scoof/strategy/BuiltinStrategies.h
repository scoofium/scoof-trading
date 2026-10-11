#pragma once

#include "robot/strategy/StrategyRegistry.h"

namespace scoof::strategies {
    // The strategies this robot comes with, EmaCross first, then AbsorptionFollow: what its
    // programs offer. A new
    // strategy is added here, and nowhere else.
    [[nodiscard]]
    const robot::StrategyRegistry& builtin_strategies();
}
