#pragma once

#include <expected>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "scoof/report/Reporter.h"
#include "scoof/robot/OptionError.h"
#include "scoof/robot/Robot.h"
#include "scoof/strategy/StrategyParam.h"
#include "scoof/strategy/StrategyValues.h"

namespace scoof::robot {
    struct TradingPlan;

    // A strategy the robot can run, as a StrategyRegistry offers it by name: the options of its
    // own, and what makes one of a plan. Adding a strategy is adding its factory to the
    // registry: neither the option parsers, the plan, nor what sets a node up name any.
    struct StrategyFactory final {
        std::string_view name;  // for --strategy, as "emacross"
        std::string_view about; // in a line, for the usage
        std::vector<StrategyParam> params;

        // Why `values` cannot be run with: one that is not what its option takes, or some that
        // do not go together. Options not given are at their fallbacks; see value().
        std::function<std::expected<void, OptionError>(const StrategyValues& values)> check;

        // The strategy, of `plan`'s instrument, size and bars, and of `values`, which check()
        // let pass; it says what it does to `reporter`, which must outlive it.
        std::function<std::unique_ptr<RobotStrategy>(RobotContext context, const TradingPlan& plan, const StrategyValues& values, Reporter& reporter)> make;

        // Whether it has an option `name`.
        [[nodiscard]]
        bool has_param(const std::string_view param) const noexcept {
            for (const StrategyParam& own: params) {
                if (own.name == param) {
                    return true;
                }
            }
            return false;
        }

        // The value of its option `name` among `values`, else the option's fallback; empty for
        // an option it has not.
        [[nodiscard]]
        std::string_view value(const StrategyValues& values, const std::string_view param) const {
            if (const std::string* given = values.find(param)) {
                return *given;
            }
            for (const StrategyParam& own: params) {
                if (own.name == param) {
                    return own.fallback;
                }
            }
            return {};
        }
    };
}
