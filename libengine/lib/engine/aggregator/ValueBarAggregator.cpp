#include "engine/aggregator/ValueBarAggregator.h"

#include <algorithm>

#include "tools/decimal/Fixed.h"

namespace scoof {
    void ValueBarAggregator::apply(const Price price, const Quantity size, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
        // Neither overflows: the threshold is at most INT64_MAX, and the magnitude of a price
        // at most 2^63, so the value still due plus one more unit's worth stays below 2^64.
        const FixedValue magnitude = details::magnitude(price.raw());
        FixedValue left = size.raw();
        do {
            const FixedValue due = _threshold - _value;
            // A price of zero adds no value, so all of the size goes into the bar.
            const FixedValue taken = magnitude == 0 ? left : std::min(left, (due + magnitude - 1) / magnitude);
            _builder.update(price, Quantity(taken, size.precision()));
            _value += magnitude * taken;
            left -= taken;
            if (_value >= _threshold) {
                close_bar(ts_venue, ts_local);
                _value = 0; // the overshoot of the least size is not carried over
            }
        } while (left != 0);
    }
}
