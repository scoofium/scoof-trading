#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof {
    // What closes a bar: a number of updates, an amount traded, or a span of time.
    enum class BarAggregation: std::uint8_t {
        Tick,   // every `step` updates
        Volume, // every `step` units of the instrument traded
        Value,  // every `step` units of the quote currency traded (price times size)
        Millisecond,
        Second,
        Minute,
        Hour,
        Day,
    };

    namespace details {
        inline constexpr std::array<std::string_view, 8> BAR_AGGREGATION_NAMES{"TICK", "VOLUME", "VALUE", "MILLISECOND", "SECOND", "MINUTE", "HOUR", "DAY"};

        // The length of one unit of a time aggregation, in milliseconds.
        constexpr std::int64_t unit_ms(const BarAggregation aggregation) noexcept {
            switch (aggregation) {
                case BarAggregation::Millisecond: return 1;
                case BarAggregation::Second:      return 1'000;
                case BarAggregation::Minute:      return 60'000;
                case BarAggregation::Hour:        return 3'600'000;
                case BarAggregation::Day:         return 86'400'000;
                default: return 0;
            }
        }
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const BarAggregation aggregation) noexcept {
        return details::BAR_AGGREGATION_NAMES[static_cast<std::size_t>(aggregation)];
    }
}
