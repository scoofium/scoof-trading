#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

#include "model/schema/Field.h"
#include "model/schema/Schema.h"

namespace scoof::collector {
    // How fresh one kind of an instrument's recorded data is at one time: when its last item
    // was received, and how long ago that is, from the start of the recording when none has
    // been. `stale` says whether that is longer than it should be, of the kinds that should
    // never go quiet that long; none of those that may, as a quiet market's trades, or funding
    // rates, which venues give only when they change.
    struct DataFreshness final {
        std::chrono::milliseconds ts{};
        std::string instrument;
        std::string_view data; // as the files name it: "trades", "quotes", "orderbook", "funding"
        std::uint64_t items = 0;
        std::optional<std::chrono::milliseconds> last{};
        std::chrono::milliseconds age{};
        std::optional<bool> stale{};
    };
}

namespace scoof {
    // Written only.
    template<>
    struct Schema<collector::DataFreshness> {
        static constexpr std::string_view name = "data_freshness";

        static constexpr std::tuple fields{
            Field{"ts", [](const collector::DataFreshness& fresh) { return fresh.ts; }},
            Field{"instrument", [](const collector::DataFreshness& fresh) { return std::string_view(fresh.instrument); }},
            Field{"data", [](const collector::DataFreshness& fresh) { return fresh.data; }},
            Field{"items", [](const collector::DataFreshness& fresh) { return fresh.items; }},
            Field{"last", [](const collector::DataFreshness& fresh) { return fresh.last; }},
            Field{"age_ms", [](const collector::DataFreshness& fresh) { return fresh.age; }},
            Field{"stale", [](const collector::DataFreshness& fresh) { return fresh.stale; }},
        };
    };
}
