#include "engine/aggregator/BarAggregator.h"

namespace scoof {
    BarAggregator::BarAggregator(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision, BarHandler handler) noexcept:
        _builder(bar_type, bar_type.spec().price_type() == PriceType::Mid ? static_cast<FixedPrecision>(price_precision + 1) : price_precision, size_precision),
        _price_precision(price_precision),
        _handler(std::move(handler)) {}

    bool BarAggregator::handle_quote(const QuoteTick& quote) noexcept {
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

    bool BarAggregator::handle_trade(const TradeTick& trade) noexcept {
        if (bar_type().spec().price_type() != PriceType::Last || !accepts(trade.instrument_id(), trade.price().precision(), trade.size().precision())) {
            return false;
        }
        apply(trade.price(), trade.size(), trade.ts_venue(), trade.ts_local());
        return true;
    }

    void BarAggregator::close_bar(const VenueTime ts_venue, const LocalTime ts_local) {
        if (const auto bar = _builder.build(ts_venue, ts_local)) {
            _handler(*bar);
        }
    }
}
