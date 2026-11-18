#pragma once

#include <chrono>
#include <utility>

#include "engine/aggregator/BarAggregator.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // Closes a bar every `step` updates, stamped with the last update's time.
    class TickBarAggregator final: public BarAggregator {
    public:
        TickBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)) {}

    protected:
        void apply(Price price, Quantity size, VenueTime ts_venue, LocalTime ts_local) noexcept override;
    };
}
