#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "Bar.h"
#include "builder/BarBuilder.h"
#include "BarType.h"
#include "QuoteTick.h"
#include "TradeTick.h"
#include "decimal/DynamicPrecision.h"
#include "decimal/Fixed.h"
#include "decimal/FixedValue.h"
#include "domain/Price.h"
#include "domain/Quantity.h"

namespace scoof {
    // Receives each bar an aggregator closes.
    using BarHandler = std::move_only_function<void(const Bar&)>;

    // Builds bars of one bar type from the quotes or trades of its instrument, and hands each
    // to a handler as it closes. Subclasses decide when that is; make_bar_aggregator() makes the
    // right one for a bar type.
    //
    // A bar type following the bid, ask or mid takes quotes; one following the last price takes
    // trades. Mid prices are kept one digit finer than the quotes, so that they are exact: the
    // mid of 1.00 and 1.01 is 1.005. The size of a mid update is the mean of the two sizes.
    class BarAggregator {
    public:
        virtual ~BarAggregator() = default;

        BarAggregator(const BarAggregator&) = delete;
        BarAggregator& operator=(const BarAggregator&) = delete;

        [[nodiscard]]
        const BarType& bar_type() const noexcept {
            return _builder.bar_type();
        }

        // Feeds a quote in. False, ignoring it, if the bar type follows trades, or the quote is
        // of another instrument or at other precisions than the aggregator was made for.
        bool handle_quote(const QuoteTick& quote) noexcept {
            const PriceType price_type = bar_type().spec().price_type();
            if (price_type == PriceType::Last || !accepts(quote.instrument_id(), quote.bid().precision(), quote.bid_size().precision())) {
                return false;
            }

            switch (price_type) {
                case PriceType::Bid:
                    apply(quote.bid(), quote.bid_size(), quote.ts_event(), quote.ts_init());
                    return true;
                case PriceType::Ask:
                    apply(quote.ask(), quote.ask_size(), quote.ts_event(), quote.ts_init());
                    return true;
                default: {
                    // (bid + ask) / 2 one digit finer is (bid + ask) * 5.
                    const auto sum = checked_add(quote.bid(), quote.ask());
                    const auto mid = sum ? checked_mul(*sum, 5) : std::nullopt;
                    if (!mid) {
                        return false;
                    }
                    const Price<> price(mid->raw(), _builder.price_precision());
                    apply(price, (quote.bid_size() + quote.ask_size()) / 2u, quote.ts_event(), quote.ts_init());
                    return true;
                }
            }
        }

        // Feeds a trade in. False, ignoring it, unless the bar type follows the last price, and
        // the trade is of its instrument and at the precisions the aggregator was made for.
        bool handle_trade(const TradeTick& trade) noexcept {
            if (bar_type().spec().price_type() != PriceType::Last || !accepts(trade.instrument_id(), trade.price().precision(), trade.size().precision())) {
                return false;
            }
            apply(trade.price(), trade.size(), trade.ts_event(), trade.ts_init());
            return true;
        }

        // Tells the aggregator the time is `now`, for time bars to close on when no update
        // comes; the others ignore it.
        virtual void on_time(std::chrono::milliseconds /*now*/) noexcept {}

    protected:
        BarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler) noexcept:
            _builder(bar_type, bar_type.spec().price_type() == PriceType::Mid ? static_cast<FixedPrecision>(price_precision + 1) : price_precision, size_precision),
            _price_precision(price_precision),
            _handler(std::move(handler)) {}

        // One update: a price and a size, at the builder's precisions.
        virtual void apply(Price<> price, Quantity<> size, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept = 0;

        // Closes the bar being built and hands it to the handler, if there is one to close.
        void close_bar(const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) {
            if (const auto bar = _builder.build(ts_event, ts_init)) {
                _handler(*bar);
            }
        }

        BarBuilder _builder;

    private:
        [[nodiscard]]
        bool accepts(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision) const noexcept {
            return instrument_id == bar_type().instrument_id() && price_precision == _price_precision && size_precision == _builder.size_precision();
        }

        FixedPrecision _price_precision; // of the updates, before a mid adds a digit
        BarHandler _handler;
    };

    // Closes a bar every `step` updates, stamped with the last update's time.
    class TickBarAggregator final: public BarAggregator {
    public:
        TickBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)) {}

    protected:
        void apply(const Price<> price, const Quantity<> size, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept override {
            _builder.update(price, size);
            if (_builder.count() == bar_type().spec().step()) {
                close_bar(ts_event, ts_init);
            }
        }
    };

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
        void apply(const Price<> price, const Quantity<> size, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept override {
            FixedValue left = size.raw();
            do {
                const FixedValue taken = std::min(left, _threshold - _builder.volume().raw());
                _builder.update(price, Quantity<>(taken, size.precision()));
                left -= taken;
                if (_builder.volume().raw() == _threshold) {
                    close_bar(ts_event, ts_init);
                }
            } while (left != 0);
        }

    private:
        FixedValue _threshold;
    };

    // Closes a bar every `step` units of the quote currency traded, price times size, stamped
    // with the last update's time. An update worth more than the bar still takes is split as
    // for volume bars, the part that closes a bar being the least size that reaches its value.
    class ValueBarAggregator final: public BarAggregator {
    public:
        // `threshold` is the step in raw units of price times size; see make_bar_aggregator().
        ValueBarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, const FixedValue threshold, BarHandler handler) noexcept:
            BarAggregator(bar_type, price_precision, size_precision, std::move(handler)),
            _threshold(threshold) {}

    protected:
        void apply(const Price<> price, const Quantity<> size, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept override {
            // Neither overflows: the threshold is at most INT64_MAX, and the magnitude of a price
            // at most 2^63, so the value still due plus one more unit's worth stays below 2^64.
            const FixedValue magnitude = details::magnitude(price.raw());
            FixedValue left = size.raw();
            do {
                const FixedValue due = _threshold - _value;
                // A price of zero adds no value, so all of the size goes into the bar.
                const FixedValue taken = magnitude == 0 ? left : std::min(left, (due + magnitude - 1) / magnitude);
                _builder.update(price, Quantity<>(taken, size.precision()));
                _value += magnitude * taken;
                left -= taken;
                if (_value >= _threshold) {
                    close_bar(ts_event, ts_init);
                    _value = 0; // the overshoot of the least size is not carried over
                }
            } while (left != 0);
        }

    private:
        FixedValue _threshold;
        FixedValue _value{0}; // of the bar being built, in raw units of price times size
    };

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

    // The aggregator for `bar_type`, building bars at the instrument's price and size
    // precisions. Null if the bar type is not Internal, as bars built here are, or its step is
    // too large to count at those precisions.
    [[nodiscard]]
    inline std::unique_ptr<BarAggregator> make_bar_aggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler, const TimeBarOptions options = {}) {
        const BarSpecification& spec = bar_type.spec();
        const bool mid = spec.price_type() == PriceType::Mid;
        if (bar_type.source() != AggregationSource::Internal || price_precision + (mid ? 1 : 0) >= DYNAMIC_PRECISION || size_precision == DYNAMIC_PRECISION) {
            return nullptr;
        }

        // A step in whole units, in raw units at `precision`, if that fits a Money's range.
        const auto raw_step = [&spec](const unsigned precision) -> std::optional<FixedValue> {
            FixedValue raw = spec.step();
            if (precision >= DYNAMIC_PRECISION || !details::scale_by_pow10(raw, precision) || raw > static_cast<FixedValue>(std::numeric_limits<SignedFixedValue>::max())) {
                return std::nullopt;
            }
            return raw;
        };

        switch (spec.aggregation()) {
            case BarAggregation::Tick:
                return std::make_unique<TickBarAggregator>(bar_type, price_precision, size_precision, std::move(handler));
            case BarAggregation::Volume: {
                const auto threshold = raw_step(size_precision);
                if (!threshold) {
                    return nullptr;
                }
                return std::make_unique<VolumeBarAggregator>(bar_type, price_precision, size_precision, *threshold, std::move(handler));
            }
            case BarAggregation::Value: {
                // Prices times sizes are at the sum of the precisions, the mid's extra digit included.
                const auto threshold = raw_step(price_precision + (mid ? 1u : 0u) + size_precision);
                if (!threshold) {
                    return nullptr;
                }
                return std::make_unique<ValueBarAggregator>(bar_type, price_precision, size_precision, *threshold, std::move(handler));
            }
            default:
                return std::make_unique<TimeBarAggregator>(bar_type, price_precision, size_precision, std::move(handler), options);
        }
    }
}
