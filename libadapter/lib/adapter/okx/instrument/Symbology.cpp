#include "adapter/okx/instrument/Symbology.h"

#include <array>

#include "adapter/common/details/TimeBars.h"

namespace scoof::adapter::okx {
    namespace {
        // Every bar a BarSpecification can express, in its own unit.
        constexpr std::array<adapter::details::TimeBars<std::string_view>, 14> BARS{{
            {"1s", 1, BarAggregation::Second},
            {"1m", 1, BarAggregation::Minute},
            {"3m", 3, BarAggregation::Minute},
            {"5m", 5, BarAggregation::Minute},
            {"15m", 15, BarAggregation::Minute},
            {"30m", 30, BarAggregation::Minute},
            {"1H", 1, BarAggregation::Hour},
            {"2H", 2, BarAggregation::Hour},
            {"4H", 4, BarAggregation::Hour},
            {"6Hutc", 6, BarAggregation::Hour},
            {"12Hutc", 12, BarAggregation::Hour},
            {"1Dutc", 1, BarAggregation::Day},
            {"2Dutc", 2, BarAggregation::Day},
            {"3Dutc", 3, BarAggregation::Day},
        }};
    }

    std::optional<InstrumentId> instrument_id(const std::string_view inst_id) noexcept {
        return InstrumentId::from(inst_id, VENUE);
    }

    std::optional<std::string_view> inst_id(const InstrumentId& id) noexcept {
        if (id.venue() != VENUE) {
            return std::nullopt;
        }
        return id.symbol();
    }

    std::optional<std::string_view> candle_bar(const BarSpecification& spec) noexcept {
        return adapter::details::time_bars_code<std::string_view>(BARS, spec);
    }

    std::optional<BarSpecification> bar_specification(const std::string_view bar) noexcept {
        return adapter::details::time_bars_spec<std::string_view>(BARS, bar);
    }
}
