#pragma once

#include <chrono>
#include <utility>

#include "engine/aggregator/BarAggregator.h"

namespace scoof {
    // Closes a bar every `step` updates, stamped with the last update's time.
    class TickBarAggregator final: public BarAggregator {
    public:
        TickBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)) {}

    protected:
        void apply(const Price<> price, const Quantity<> size, const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept override {
            _builder.update(price, size);
            if (_builder.count() == bar_type().spec().step()) {
                close_bar(ts_venue, ts_local);
            }
        }
    };
}
