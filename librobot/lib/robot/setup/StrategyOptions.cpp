#include "robot/setup/StrategyOptions.h"

#include <format>

#include "robot/strategy/StrategyParam.h"

namespace scoof::robot {
    std::expected<bool, OptionError> take_strategy_option(const std::span<const std::string_view> args, std::size_t& i, StrategyOptions& options,
                                                          const StrategyRegistry& strategies) {
        const std::string_view arg = args[i];
        const StrategyParam* own = arg.starts_with("--") ? strategies.param(arg.substr(2)) : nullptr;
        if (arg != "--strategy" && own == nullptr) {
            return false;
        }
        if (own != nullptr && own->flag) {
            options.params.set(own->name, "true");
            return true;
        }
        if (i + 1 == args.size()) {
            return std::unexpected(OptionError{OptionErrc::missing_value, std::format("{} needs a value", arg)});
        }
        const std::string_view value = args[++i];
        if (own != nullptr) {
            options.params.set(own->name, value);
        } else {
            options.strategy = std::string(value);
        }
        return true;
    }
}
