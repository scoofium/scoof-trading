#include "scoof/strategy/BuiltinStrategies.h"

#include <cassert>

#include "scoof/strategy/EmaCross.h"

namespace scoof::robot {
    const StrategyRegistry& builtin_strategies() {
        static const StrategyRegistry registry = [] {
            StrategyRegistry made;
            // The first of its name, so the registry takes it.
            [[maybe_unused]] const bool added = made.add(ema_cross_factory());
            assert(added);
            return made;
        }();
        return registry;
    }
}
