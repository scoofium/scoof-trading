#pragma once

#include <string_view>

namespace scoof::robot {
    // A parameter of a strategy's own, as its factory declares it: in a strategy file, a member
    // of "params" by this name; see StrategyFile.h.
    struct StrategyParam final {
        std::string_view name;     // as "fast"
        std::string_view fallback; // its value when not given; "false" for a flag
        std::string_view help;     // what a value of it is, as "a period of bars"
        // True or false, and nothing else.
        bool flag = false;
        // An instrument id, which falls back to the instrument the program trades by default,
        // the venue's, when the program has one: `fallback` is for a program that has none.
        bool instrument = false;
    };
}
