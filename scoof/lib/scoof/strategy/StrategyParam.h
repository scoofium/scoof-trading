#pragma once

#include <string_view>

namespace scoof::robot {
    // An option of a strategy's own, as its factory declares it: on the command line, `--<name>
    // VALUE`.
    struct StrategyParam final {
        std::string_view name;     // without the dashes, as "fast"
        std::string_view fallback; // its value when not given
        std::string_view help;     // what a value of it is, as "a period of bars"
    };
}
