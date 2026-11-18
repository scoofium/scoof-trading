#pragma once

#include <algorithm>
#include <chrono>
#include <utility>

#include "engine/aggregator/BarAggregator.h"
#include "model/domain/Timestamp.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // Closes a bar every `step` units of the quote currency traded, price times size, stamped
    // with the last update's time. An update worth more than the bar still takes is split as
    // for volume bars, the part that closes a bar being the least size that reaches its value.
    class ValueBarAggregator final: public BarAggregator {
    public:
        // `threshold` is the step in raw units of price times size; see make_bar_aggregator().
        ValueBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, const FixedValue threshold, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)),
            _threshold(threshold) {}

    protected:
        void apply(Price price, Quantity size, VenueTime ts_venue, LocalTime ts_local) noexcept override;

    private:
        FixedValue _threshold;
        FixedValue _value{0}; // of the bar being built, in raw units of price times size
    };
}
