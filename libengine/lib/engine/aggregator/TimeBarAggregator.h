#pragma once

#include <chrono>
#include <optional>
#include <utility>

#include "engine/aggregator/BarAggregator.h"
#include "engine/aggregator/TimeBarOptions.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // Closes a bar at the end of each span of the bar type's interval, stamped with that end.
    // Spans are aligned to the epoch: 1-MINUTE bars close on whole minutes, 1-DAY bars at
    // midnight UTC. A span closes when an update at or past its end arrives, or when on_time()
    // reports such a time; an update older than the open span is ignored.
    class TimeBarAggregator final: public BarAggregator {
    public:
        TimeBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler, const TimeBarOptions options = {}) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)),
            _interval(bar_type.spec().interval()),
            _options(options) {}

        void on_time(const LocalTime now) noexcept override {
            // Spans end by the venue's clock; with no update to say so, ours says it has passed.
            close_spans(now.since_epoch(), now);
        }

        // The end of the open span, if one has opened yet.
        [[nodiscard]]
        std::optional<VenueTime> span_end() const noexcept {
            return _span_end;
        }

    protected:
        void apply(const Price<> price, const Quantity<> size, const VenueTime ts_venue, const LocalTime ts_local) noexcept override {
            if (!_span_end) {
                _span_end = span_start(ts_venue) + _interval;
            } else if (ts_venue < *_span_end - _interval) {
                return; // late: its span has closed
            } else {
                close_spans(ts_venue, ts_local);
            }
            _builder.update(price, size);
        }

    private:
        // Closes every span that ends at or before `now`.
        void close_spans(const VenueTime now, const LocalTime ts_local) noexcept {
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

        // The start of the span holding `ts`: `ts` rounded down to the interval, also below zero.
        [[nodiscard]]
        VenueTime span_start(const VenueTime ts) const noexcept {
            const auto interval = _interval.count();
            const auto count = ts.since_epoch().count();
            const auto remainder = count % interval;
            return std::chrono::milliseconds(count - remainder - (remainder < 0 ? interval : 0));
        }

        std::chrono::milliseconds _interval;
        TimeBarOptions _options;
        std::optional<VenueTime> _span_end;
    };
}
