#pragma once

#include "scoof/strategy/StrategyRegistry.h"

namespace scoof::robot {
    // The strategies the robot comes with, EmaCross first: what the programs offer unless given
    // a registry of their own. A new strategy is added here, and nowhere else.
    [[nodiscard]]
    const StrategyRegistry& builtin_strategies();
}
