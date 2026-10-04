#pragma once

#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "bar/BarSpecification.h"
#include "bar/BarType.h"
#include "bar/aggregator/BarAggregator.h"
#include "bar/aggregator/TickBarAggregator.h"
#include "bar/aggregator/TimeBarAggregator.h"
#include "bar/aggregator/ValueBarAggregator.h"
#include "bar/aggregator/VolumeBarAggregator.h"
#include "decimal/DynamicPrecision.h"
#include "decimal/Fixed.h"
#include "decimal/FixedValue.h"

namespace scoof {
    // The aggregator for `bar_type`, building bars at the instrument's price and size
    // precisions. Null if the bar type is not Internal, as bars built here are, or its step is
    // too large to count at those precisions.
    [[nodiscard]]
    inline std::unique_ptr<BarAggregator> make_bar_aggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler, const TimeBarOptions options = {}) {
        const BarSpecification& spec = bar_type.spec();
        const bool mid = spec.price_type() == PriceType::Mid;
        if (bar_type.source() != AggregationSource::Internal || price_precision + (mid ? 1 : 0) >= DYNAMIC_PRECISION || size_precision == DYNAMIC_PRECISION) {
            return nullptr;
        }

        // A step in whole units, in raw units at `precision`, if that fits a Money's range.
        const auto raw_step = [&spec](const unsigned precision) -> std::optional<FixedValue> {
            FixedValue raw = spec.step();
            if (precision >= DYNAMIC_PRECISION || !details::scale_by_pow10(raw, precision) || raw > static_cast<FixedValue>(std::numeric_limits<SignedFixedValue>::max())) {
                return std::nullopt;
            }
            return raw;
        };

        switch (spec.aggregation()) {
            case BarAggregation::Tick:
                return std::make_unique<TickBarAggregator>(bar_type, price_precision, size_precision, std::move(handler));
            case BarAggregation::Volume: {
                const auto threshold = raw_step(size_precision);
                if (!threshold) {
                    return nullptr;
                }
                return std::make_unique<VolumeBarAggregator>(bar_type, price_precision, size_precision, *threshold, std::move(handler));
            }
            case BarAggregation::Value: {
                // Prices times sizes are at the sum of the precisions, the mid's extra digit included.
                const auto threshold = raw_step(price_precision + (mid ? 1u : 0u) + size_precision);
                if (!threshold) {
                    return nullptr;
                }
                return std::make_unique<ValueBarAggregator>(bar_type, price_precision, size_precision, *threshold, std::move(handler));
            }
            default:
                return std::make_unique<TimeBarAggregator>(bar_type, price_precision, size_precision, std::move(handler), options);
        }
    }
}
