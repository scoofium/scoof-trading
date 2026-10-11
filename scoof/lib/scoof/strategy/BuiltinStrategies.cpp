#include "scoof/strategy/BuiltinStrategies.h"

#include <cassert>

#include "scoof/strategy/EmaCross.h"

namespace scoof::strategies {
    const robot::StrategyRegistry& builtin_strategies() {
        static const robot::StrategyRegistry registry = [] {
            robot::StrategyRegistry made;
            // The first of its name, so the registry takes it.
            [[maybe_unused]] const bool added = made.add(ema_cross_factory());
            assert(added);
            return made;
        }();
        return registry;
    }
}
