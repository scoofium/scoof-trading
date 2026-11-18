#include "engine/aggregator/TimeBarAggregator.h"

namespace scoof {
    void TimeBarAggregator::apply(const Price price, const Quantity size, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
        if (!_span_end) {
            _span_end = span_start(ts_venue) + _interval;
        } else if (ts_venue < *_span_end - _interval) {
            return; // late: its span has closed
        } else {
            close_spans(ts_venue, ts_local);
        }
        _builder.update(price, size);
    }

    void TimeBarAggregator::close_spans(const VenueTime now, const LocalTime ts_local) noexcept {
        while (_span_end && *_span_end <= now) {
            if (_builder.count() != 0 || _options.build_with_no_updates) {
                close_bar(*_span_end, ts_local);
                _span_end = *_span_end + _interval;
            } else {
                // Nothing to build until `now`: jump straight to the span holding it.
                _span_end = span_start(now) + _interval;
            }
        }
    }

    VenueTime TimeBarAggregator::span_start(const VenueTime ts) const noexcept {
        const auto interval = _interval.count();
        const auto count = ts.since_epoch().count();
        const auto remainder = count % interval;
        return std::chrono::milliseconds(count - remainder - (remainder < 0 ? interval : 0));
    }
}
