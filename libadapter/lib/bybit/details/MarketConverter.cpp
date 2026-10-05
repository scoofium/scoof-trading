#include "MarketConverter.h"

#include "decimal/FixedValue.h"

namespace scoof::adapter::bybit::details {
    namespace {
        using protocol::Decimal;

        std::optional<Price<>> price(const InstrumentSpec& spec, const Decimal value) noexcept {
            return spec.make_price(Price<>(value.raw(), value.precision()));
        }

        std::optional<Quantity<>> quantity(const InstrumentSpec& spec, const Decimal value) noexcept {
            if (value.raw() < 0) {
                return std::nullopt;
            }
            return spec.make_quantity(Quantity<>(static_cast<FixedValue>(value.raw()), value.precision()));
        }
    }

    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const scoof::bybit::OrderBookLevel& bid, const scoof::bybit::OrderBookLevel& ask,
                                      const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) {
        const auto bid_price = price(spec, bid.price);
        const auto ask_price = price(spec, ask.price);
        const auto bid_size = quantity(spec, bid.size);
        const auto ask_size = quantity(spec, ask.size);
        if (!bid_price || !ask_price || !bid_size || !ask_size) {
            return std::nullopt;
        }
        return QuoteTick(spec.id(), spec.price_precision(), spec.size_precision(), bid_price->raw(), ask_price->raw(), bid_size->raw(), ask_size->raw(), ts_event, ts_init);
    }

    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const scoof::bybit::PublicTrade& trade, const std::chrono::milliseconds ts_init) {
        const auto trade_price = price(spec, trade.price);
        const auto trade_size = quantity(spec, trade.size);
        if (!trade_price || !trade_size) {
            return std::nullopt;
        }
        const AggressorSide aggressor = trade.side == scoof::bybit::Side::Buy ? AggressorSide::Buyer : AggressorSide::Seller;
        return TradeTick::from(spec.id(), *trade_price, *trade_size, aggressor, trade.trade_id, trade.time, ts_init);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::Kline& kline, const std::chrono::milliseconds ts_init) {
        if (!kline.confirm) {
            return std::nullopt;
        }
        const auto open = price(spec, kline.open);
        const auto high = price(spec, kline.high);
        const auto low = price(spec, kline.low);
        const auto close = price(spec, kline.close);
        const auto volume = quantity(spec, kline.volume);
        if (!open || !high || !low || !close || !volume) {
            return std::nullopt;
        }
        return Bar::from(bar_type, *open, *high, *low, *close, *volume, kline.end + std::chrono::milliseconds(1), ts_init);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::HistoricalKline& kline, const std::chrono::milliseconds interval,
                              const std::chrono::milliseconds ts_init) {
        const auto open = price(spec, kline.open);
        const auto high = price(spec, kline.high);
        const auto low = price(spec, kline.low);
        const auto close = price(spec, kline.close);
        const auto volume = quantity(spec, kline.volume);
        if (!open || !high || !low || !close || !volume) {
            return std::nullopt;
        }
        return Bar::from(bar_type, *open, *high, *low, *close, *volume, kline.start + interval, ts_init);
    }
}
