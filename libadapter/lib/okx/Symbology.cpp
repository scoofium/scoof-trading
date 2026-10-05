#include "Symbology.h"

#include <array>
#include <cstdint>

#include "bar/BarAggregation.h"
#include "bar/PriceType.h"

namespace scoof::adapter::okx {
    namespace {
        struct CandleBars final {
            std::string_view bar;
            std::uint64_t step;
            BarAggregation aggregation;
        };

        // Every bar a BarSpecification can express, in its own unit.
        constexpr std::array<CandleBars, 14> BARS{{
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
        // Candles are of traded prices.
        if (spec.price_type() != PriceType::Last || !spec.is_time_aggregated()) {
            return std::nullopt;
        }
        for (const auto& bars: BARS) {
            const auto canonical = BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            if (canonical && canonical->interval() == spec.interval()) {
                return bars.bar;
            }
        }
        return std::nullopt;
    }

    std::optional<BarSpecification> bar_specification(const std::string_view bar) noexcept {
        for (const auto& bars: BARS) {
            if (bars.bar == bar) {
                return BarSpecification::from(bars.step, bars.aggregation, PriceType::Last);
            }
        }
        return std::nullopt;
    }
}
