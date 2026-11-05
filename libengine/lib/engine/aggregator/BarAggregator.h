#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <utility>

#include "engine/aggregator/BarBuilder.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/decimal/FixedValue.h"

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
                    apply(quote.bid(), quote.bid_size(), quote.ts_venue(), quote.ts_local());
                    return true;
                case PriceType::Ask:
                    apply(quote.ask(), quote.ask_size(), quote.ts_venue(), quote.ts_local());
                    return true;
                default: {
                    const auto mid = quote.mid_price(); // at the builder's precision, one digit finer
                    if (!mid) {
                        return false;
                    }
                    apply(*mid, (quote.bid_size() + quote.ask_size()) / 2u, quote.ts_venue(), quote.ts_local());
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
            apply(trade.price(), trade.size(), trade.ts_venue(), trade.ts_local());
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
        virtual void apply(Price<> price, Quantity<> size, std::chrono::milliseconds ts_venue, std::chrono::milliseconds ts_local) noexcept = 0;

        // Closes the bar being built and hands it to the handler, if there is one to close.
        void close_bar(const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) {
            if (const auto bar = _builder.build(ts_venue, ts_local)) {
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
}
