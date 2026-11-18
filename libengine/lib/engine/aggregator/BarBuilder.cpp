#include "engine/aggregator/BarBuilder.h"

#include <cassert>

namespace scoof {
    void BarBuilder::update(const Price price, const Quantity size) noexcept {
        assert(price.precision() == _price_precision && size.precision() == _size_precision && "an update at other precisions");
        const SignedFixedValue raw = price.raw();
        if (_count == 0) {
            _open = _high = _low = raw;
        } else {
            _high = raw > _high ? raw : _high;
            _low = raw < _low ? raw : _low;
        }
        _close = raw;
        _volume = (Quantity(_volume, _size_precision) + size).raw();
        ++_count;
    }

    std::optional<Bar> BarBuilder::build(const VenueTime ts_venue, const LocalTime ts_local) noexcept {
        if (_count == 0) {
            if (!_last_close) {
                return std::nullopt;
            }
            _open = _high = _low = _close = *_last_close;
        }

        const auto bar = Bar::from(_bar_type, price(_open), price(_high), price(_low), price(_close), volume(), ts_venue, ts_local);
        assert(bar.has_value() && "the builder's prices are consistent by construction");
        _last_close = _close;
        _count = 0;
        _volume = 0;
        return bar;
    }
}
