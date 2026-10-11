#pragma once

#include <string_view>

namespace scoof::robot {
    // An option of a strategy's own, as its factory declares it: on the command line, `--<name>
    // VALUE`, or `--<name>` alone for a flag.
    struct StrategyParam final {
        std::string_view name;     // without the dashes, as "fast"
        std::string_view fallback; // its value when not given; "false" for a flag
        std::string_view help;     // what a value of it is, as "a period of bars"
        // Takes no value: "true" when given.
        bool flag = false;
        // An instrument id, which falls back to the instrument the program trades by default,
        // the venue's, when the program has one: `fallback` is for a program that has none.
        bool instrument = false;
    };
}
