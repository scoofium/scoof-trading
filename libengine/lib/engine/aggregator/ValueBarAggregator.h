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
        void apply(const Price<> price, const Quantity<> size, const VenueTime ts_venue, const LocalTime ts_local) noexcept override {
            // Neither overflows: the threshold is at most INT64_MAX, and the magnitude of a price
            // at most 2^63, so the value still due plus one more unit's worth stays below 2^64.
            const FixedValue magnitude = details::magnitude(price.raw());
            FixedValue left = size.raw();
            do {
                const FixedValue due = _threshold - _value;
                // A price of zero adds no value, so all of the size goes into the bar.
                const FixedValue taken = magnitude == 0 ? left : std::min(left, (due + magnitude - 1) / magnitude);
                _builder.update(price, Quantity<>(taken, size.precision()));
                _value += magnitude * taken;
                left -= taken;
                if (_value >= _threshold) {
                    close_bar(ts_venue, ts_local);
                    _value = 0; // the overshoot of the least size is not carried over
                }
            } while (left != 0);
        }

    private:
        FixedValue _threshold;
        FixedValue _value{0}; // of the bar being built, in raw units of price times size
    };
}
