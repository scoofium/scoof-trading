#pragma once

#include <algorithm>
#include <chrono>
#include <utility>

#include "engine/aggregator/BarAggregator.h"
#include "model/domain/Timestamp.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // Closes a bar every `step` units of the instrument traded, stamped with the last update's
    // time. An update larger than what the bar still takes is split: the part that fills the
    // bar closes it, and the rest goes into the next ones.
    class VolumeBarAggregator final: public BarAggregator {
    public:
        // `threshold` is the step in raw units of the size precision; see make_bar_aggregator().
        VolumeBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, const FixedValue threshold, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)),
            _threshold(threshold) {}

    protected:
        void apply(Price price, Quantity size, VenueTime ts_venue, LocalTime ts_local) noexcept override;

    private:
        FixedValue _threshold;
    };
}
