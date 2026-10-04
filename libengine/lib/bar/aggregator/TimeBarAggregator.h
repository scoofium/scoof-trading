#pragma once

#include <chrono>
#include <optional>
#include <utility>

#include "bar/aggregator/BarAggregator.h"

namespace scoof {
    struct TimeBarOptions {
        // Whether a span without updates still makes a bar, flat at the last close, as
        // NautilusTrader does by default; otherwise such spans are skipped.
        bool build_with_no_updates = true;
    };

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

        void on_time(const std::chrono::milliseconds now) noexcept override {
            close_spans(now, now);
        }

        // The end of the open span, if one has opened yet.
        [[nodiscard]]
        std::optional<std::chrono::milliseconds> span_end() const noexcept {
            return _span_end;
        }

    protected:
        void apply(const Price<> price, const Quantity<> size, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept override {
            if (!_span_end) {
                _span_end = span_start(ts_event) + _interval;
            } else if (ts_event < *_span_end - _interval) {
                return; // late: its span has closed
            } else {
                close_spans(ts_event, ts_init);
            }
            _builder.update(price, size);
        }

    private:
        // Closes every span that ends at or before `now`.
        void close_spans(const std::chrono::milliseconds now, const std::chrono::milliseconds ts_init) noexcept {
            while (_span_end && *_span_end <= now) {
                if (_builder.count() != 0 || _options.build_with_no_updates) {
                    close_bar(*_span_end, ts_init);
                    *_span_end += _interval;
                } else {
                    // Nothing to build until `now`: jump straight to the span holding it.
                    _span_end = span_start(now) + _interval;
                }
            }
        }

        // The start of the span holding `ts`: `ts` rounded down to the interval, also below zero.
        [[nodiscard]]
        std::chrono::milliseconds span_start(const std::chrono::milliseconds ts) const noexcept {
            const auto interval = _interval.count();
            const auto remainder = ts.count() % interval;
            return std::chrono::milliseconds(ts.count() - remainder - (remainder < 0 ? interval : 0));
        }

        std::chrono::milliseconds _interval;
        TimeBarOptions _options;
        std::optional<std::chrono::milliseconds> _span_end;
    };
}
