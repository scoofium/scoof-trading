#include "Symbology.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <utility>

#include "bar/BarAggregation.h"
#include "bar/PriceType.h"
#include "str/CString.h"

namespace scoof::adapter::bybit {
    namespace {
        // The suffix of each category, in the order of the enumerators.
        constexpr std::array<std::string_view, 4> CATEGORY_SUFFIXES{"SPOT", "LINEAR", "INVERSE", "OPTION"};

        struct IntervalBars final {
            api::KlineInterval interval;
            std::uint64_t step;
            BarAggregation aggregation;
        };

        // Every interval a BarSpecification can express, in its own unit.
        constexpr std::array<IntervalBars, 11> INTERVALS{{
            {api::KlineInterval::Minute1, 1, BarAggregation::Minute},
            {api::KlineInterval::Minute3, 3, BarAggregation::Minute},
            {api::KlineInterval::Minute5, 5, BarAggregation::Minute},
            {api::KlineInterval::Minute15, 15, BarAggregation::Minute},
            {api::KlineInterval::Minute30, 30, BarAggregation::Minute},
            {api::KlineInterval::Hour1, 1, BarAggregation::Hour},
            {api::KlineInterval::Hour2, 2, BarAggregation::Hour},
            {api::KlineInterval::Hour4, 4, BarAggregation::Hour},
            {api::KlineInterval::Hour6, 6, BarAggregation::Hour},
            {api::KlineInterval::Hour12, 12, BarAggregation::Hour},
            {api::KlineInterval::Day, 1, BarAggregation::Day},
        }};
    }

    std::optional<InstrumentId> instrument_id(const api::Category category, const std::string_view symbol) {
        // Built inline, as it is for every quote and trade received: no allocation.
        CString<InstrumentId::MAX_LEN> value;
        if (symbol.empty() || !value.append(symbol) || !value.push_back('-') || !value.append(CATEGORY_SUFFIXES[static_cast<std::size_t>(category)])) {
            return std::nullopt;
        }
        return InstrumentId::from(value.view(), VENUE);
    }

    std::optional<BybitSymbol> bybit_symbol(const InstrumentId& id) noexcept {
        if (id.venue() != VENUE) {
            return std::nullopt;
        }
        // The category follows the last '-', as option symbols have dashes of their own.
        const std::string_view value = id.symbol();
        const auto dash = value.rfind('-');
        if (dash == std::string_view::npos || dash == 0) {
            return std::nullopt;
        }
        const std::string_view suffix = value.substr(dash + 1);
        for (std::size_t i = 0; i < CATEGORY_SUFFIXES.size(); ++i) {
            if (suffix == CATEGORY_SUFFIXES[i]) {
                return BybitSymbol{.category = static_cast<api::Category>(i), .symbol = value.substr(0, dash)};
            }
        }
        return std::nullopt;
    }

    std::optional<api::KlineInterval> kline_interval(const BarSpecification& spec) noexcept {
        // Klines are of traded prices.
        if (spec.price_type() != PriceType::Last || !spec.is_time_aggregated()) {
            return std::nullopt;
        }
        for (const auto& bars: INTERVALS) {
            const auto canonical = BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            if (canonical && canonical->interval() == spec.interval()) {
                return bars.interval;
            }
        }
        return std::nullopt;
    }

    std::optional<BarSpecification> bar_specification(const api::KlineInterval interval) noexcept {
        for (const auto& bars: INTERVALS) {
            if (bars.interval == interval) {
                return BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            }
        }
        return std::nullopt;
    }
}
