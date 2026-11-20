#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "output/report/Reporter.h"
#include "robot/Robot.h"
#include "robot/setup/OptionError.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyParam.h"
#include "robot/strategy/StrategyValues.h"

namespace scoof::robot {
    // A strategy the robot can run, as a StrategyRegistry offers it by name: the parameters of
    // its own, what it needs for given values of them, and what makes it. Everything about a
    // strategy is here: what it trades, how much, and the limits it is held to are options of
    // its own like any other, so that neither the strategy file's reader, the plan, nor what
    // sets a node up know any strategy, or what one trades.
    struct StrategyFactory final {
        std::string_view name;  // the "strategy" of a strategy file, as "emacross"
        std::string_view about; // in a line, for the usage
        std::vector<StrategyParam> params;

        // What running it with `values` takes; why not, for a value that is not what its option
        // takes, or values that do not go together. `values` are resolved: every parameter of its
        // is among them, at its fallback if not given; see resolve().
        std::function<std::expected<StrategyNeeds, OptionError>(const StrategyValues& values)> needs;

        // The strategy, of resolved `values` that needs() let pass; it says what it does to
        // `reporter`, which must outlive it.
        std::function<std::unique_ptr<RobotStrategy>(RobotContext context, const StrategyValues& values, output::Reporter& reporter)> make;

        // Its option `name`; null if it has none.
        [[nodiscard]]
        const StrategyParam* param(const std::string_view option) const noexcept {
            for (const StrategyParam& own: params) {
                if (own.name == option) {
                    return &own;
                }
            }
            return nullptr;
        }

        // `given` with every parameter of its not among them set: an instrument to
        // `default_instrument`, if there is one, and the others to their fallbacks.
        [[nodiscard]]
        StrategyValues resolve(StrategyValues given, const std::string_view default_instrument) const {
            for (const StrategyParam& own: params) {
                if (given.find(own.name) == nullptr) {
                    given.set(own.name, own.instrument && !default_instrument.empty() ? default_instrument : own.fallback);
                }
            }
            return given;
        }
    };
}
