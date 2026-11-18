#include "engine/aggregator/TickBarAggregator.h"

namespace scoof {
    void TickBarAggregator::apply(const Price price, const Quantity size, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
        _builder.update(price, size);
        if (_builder.count() == bar_type().spec().step()) {
            close_bar(ts_venue, ts_local);
        }
    }
}
