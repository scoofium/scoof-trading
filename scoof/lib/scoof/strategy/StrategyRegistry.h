#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "scoof/strategy/StrategyFactory.h"

namespace scoof::robot {
    // The strategies a program offers, by name. The first added is the one run when none is
    // asked for. A factory stays where it is once added, so plans may point at it for as long
    // as the registry lives.
    class StrategyRegistry final {
    public:
        // Takes `factory`; false, taking nothing, if one of its name is there already.
        bool add(StrategyFactory factory);

        // Null for a name it has not.
        [[nodiscard]]
        const StrategyFactory* find(std::string_view name) const noexcept;

        // The strategy run unless another is asked for; null if it has none.
        [[nodiscard]]
        const StrategyFactory* first() const noexcept {
            return _factories.empty() ? nullptr : _factories.front().get();
        }

        // Whether any of its strategies has an option `name`: an argument of that name is then
        // a strategy's, whichever is asked for.
        [[nodiscard]]
        bool has_param(std::string_view name) const noexcept;

        // Its names, as "emacross, other", for an error to list.
        [[nodiscard]]
        std::string names() const;

        // Each strategy with its options and their fallbacks, a line each, for a program's usage.
        [[nodiscard]]
        std::string usage() const;

    private:
        std::vector<std::unique_ptr<const StrategyFactory>> _factories;
    };
}
