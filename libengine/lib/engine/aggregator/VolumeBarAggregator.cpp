#include "engine/aggregator/VolumeBarAggregator.h"

#include <algorithm>

namespace scoof {
    void VolumeBarAggregator::apply(const Price price, const Quantity size, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
        FixedValue left = size.raw();
        do {
            const FixedValue taken = std::min(left, _threshold - _builder.volume().raw());
            _builder.update(price, Quantity(taken, size.precision()));
            left -= taken;
            if (_builder.volume().raw() == _threshold) {
                close_bar(ts_venue, ts_local);
            }
        } while (left != 0);
    }
}
