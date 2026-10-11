#include "scoof/strategy/BuiltinStrategies.h"

#include <cassert>

#include "scoof/strategy/AbsorptionFollow.h"
#include "scoof/strategy/EmaCross.h"

namespace scoof::strategies {
    const robot::StrategyRegistry& builtin_strategies() {
        static const robot::StrategyRegistry registry = [] {
            robot::StrategyRegistry made;
            // Each the first of its name, and their shared options of one kind, so the registry
            // takes them.
            [[maybe_unused]] const bool added = made.add(ema_cross_factory()) && made.add(absorption_follow_factory());
            assert(added);
            return made;
        }();
        return registry;
    }
}
