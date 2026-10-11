#include "adapter/bybit/instrument/Symbology.h"

#include <array>

#include "adapter/common/details/TimeBars.h"
#include "tools/str/CString.h"

namespace scoof::adapter::bybit {
    namespace {
        // The suffix of each category, in the order of the enumerators.
        constexpr std::array<std::string_view, 4> CATEGORY_SUFFIXES{"SPOT", "LINEAR", "INVERSE", "OPTION"};

        // Every interval a BarSpecification can express, in its own unit.
        constexpr std::array<adapter::details::TimeBars<api::KlineInterval>, 11> INTERVALS{{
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
        return adapter::details::time_bars_code<api::KlineInterval>(INTERVALS, spec);
    }

    std::optional<BarSpecification> bar_specification(const api::KlineInterval interval) noexcept {
        return adapter::details::time_bars_spec<api::KlineInterval>(INTERVALS, interval);
    }
}
