#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>
#include <variant>

#include "model/domain/Timestamp.h"

namespace scoof {
    // What a strategy shows of itself, by name, for a dashboard or a log to show: its fast
    // average, its signal, what it waits for. Strategy::publish_value() puts it on the node's
    // bus under "strategy.<strategy id>.<name>", and whoever subscribes to that takes it.
    //
    // It views what it names, which lasts only while it is delivered: a subscriber copies what
    // it keeps. So showing a value costs no allocation.
    struct StrategyValue final {
        using Value = std::variant<bool, std::int64_t, double, std::string_view>;

        std::string_view strategy; // its id
        std::string_view name;
        Value value;
        LocalTime ts{}; // the strategy's clock's, when shown
    };

    // The topics of strategies' values start with it: "strategy.*" takes every strategy's.
    inline constexpr std::string_view STRATEGY_VALUE_TOPIC = "strategy.";
}
