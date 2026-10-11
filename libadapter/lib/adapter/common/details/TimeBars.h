#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "model/bar/BarAggregation.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/PriceType.h"

namespace scoof::adapter::details {
    // A venue's interval of klines or candles, `Code` in its API, and the bars of it in its own
    // unit: 5 minutes is 5-MINUTE-LAST.
    template<typename Code>
    struct TimeBars final {
        Code code;
        std::uint64_t step;
        BarAggregation aggregation;
    };

    // The code in `table` of bars made to `spec`: last-price bars, as klines and candles are of
    // traded prices, of an interval in the table, in any unit (60-MINUTE and 1-HOUR alike).
    template<typename Code>
    [[nodiscard]]
    std::optional<Code> time_bars_code(const std::span<const TimeBars<Code>> table, const BarSpecification& spec) noexcept {
        if (spec.price_type() != PriceType::Last || !spec.is_time_aggregated()) {
            return std::nullopt;
        }
        for (const auto& bars: table) {
            const auto canonical = BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            if (canonical && canonical->interval() == spec.interval()) {
                return bars.code;
            }
        }
        return std::nullopt;
    }

    // The bars of `code` in `table`, in its own unit; nothing for a code not in it.
    template<typename Code>
    [[nodiscard]]
    std::optional<BarSpecification> time_bars_spec(const std::span<const TimeBars<Code>> table, const Code& code) noexcept {
        for (const auto& bars: table) {
            if (bars.code == code) {
                return BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            }
        }
        return std::nullopt;
    }
}
