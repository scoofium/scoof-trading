#include "adapter/binance/instrument/Symbology.h"

#include <array>

#include "adapter/common/details/TimeBars.h"
#include "tools/str/CString.h"

namespace scoof::adapter::binance {
    namespace {
        // The suffix of USDⓈ-M futures, the market the adapter serves.
        constexpr std::string_view LINEAR_SUFFIX = "-LINEAR";

        // Every interval a BarSpecification can express, in its own unit.
        constexpr std::array<adapter::details::TimeBars<api::KlineInterval>, 12> INTERVALS{{
            {api::KlineInterval::Minute1, 1, BarAggregation::Minute},
            {api::KlineInterval::Minute3, 3, BarAggregation::Minute},
            {api::KlineInterval::Minute5, 5, BarAggregation::Minute},
            {api::KlineInterval::Minute15, 15, BarAggregation::Minute},
            {api::KlineInterval::Minute30, 30, BarAggregation::Minute},
            {api::KlineInterval::Hour1, 1, BarAggregation::Hour},
            {api::KlineInterval::Hour2, 2, BarAggregation::Hour},
            {api::KlineInterval::Hour4, 4, BarAggregation::Hour},
            {api::KlineInterval::Hour6, 6, BarAggregation::Hour},
            {api::KlineInterval::Hour8, 8, BarAggregation::Hour},
            {api::KlineInterval::Hour12, 12, BarAggregation::Hour},
            {api::KlineInterval::Day1, 1, BarAggregation::Day},
        }};
    }

    std::optional<InstrumentId> instrument_id(const std::string_view symbol) {
        // Built inline, as it is for every quote and trade received: no allocation.
        CString<InstrumentId::MAX_LEN> value;
        if (symbol.empty() || !value.append(symbol) || !value.append(LINEAR_SUFFIX)) {
            return std::nullopt;
        }
        return InstrumentId::from(value.view(), VENUE);
    }

    std::optional<std::string_view> binance_symbol(const InstrumentId& id) noexcept {
        const std::string_view value = id.symbol();
        if (id.venue() != VENUE || !value.ends_with(LINEAR_SUFFIX) || value.size() == LINEAR_SUFFIX.size()) {
            return std::nullopt;
        }
        return value.substr(0, value.size() - LINEAR_SUFFIX.size());
    }

    std::optional<api::KlineInterval> kline_interval(const BarSpecification& spec) noexcept {
        return adapter::details::time_bars_code<api::KlineInterval>(INTERVALS, spec);
    }

    std::optional<BarSpecification> bar_specification(const api::KlineInterval interval) noexcept {
        return adapter::details::time_bars_spec<api::KlineInterval>(INTERVALS, interval);
    }
}
