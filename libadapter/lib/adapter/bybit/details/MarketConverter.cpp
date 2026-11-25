#include "adapter/bybit/details/MarketConverter.h"

#include "adapter/common/details/Decimals.h"

namespace scoof::adapter::bybit::details {
    namespace {
        using adapter::details::price;
        using adapter::details::quantity;

        // A kline, pushed or from the REST API, as a bar closed at `ts_venue`.
        template<typename Kline>
        [[nodiscard]]
        std::optional<Bar> bar_of(const InstrumentSpec& spec, const BarType& bar_type, const Kline& kline, const VenueTime ts_venue,
                                  const LocalTime ts_local) {
            const auto open = price(spec, kline.open);
            const auto high = price(spec, kline.high);
            const auto low = price(spec, kline.low);
            const auto close = price(spec, kline.close);
            const auto volume = quantity(spec, kline.volume);
            if (!open || !high || !low || !close || !volume) {
                return std::nullopt;
            }
            return Bar::from(bar_type, *open, *high, *low, *close, *volume, ts_venue, ts_local);
        }
    }

    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const scoof::bybit::OrderBookLevel& bid, const scoof::bybit::OrderBookLevel& ask,
                                      const VenueTime ts_venue, const LocalTime ts_local) {
        const auto bid_price = price(spec, bid.price);
        const auto ask_price = price(spec, ask.price);
        const auto bid_size = quantity(spec, bid.size);
        const auto ask_size = quantity(spec, ask.size);
        if (!bid_price || !ask_price || !bid_size || !ask_size) {
            return std::nullopt;
        }
        return QuoteTick::from(spec.id(), *bid_price, *ask_price, *bid_size, *ask_size, ts_venue, ts_local);
    }

    FundingRate to_funding(const InstrumentSpec& spec, const protocol::Decimal rate, const std::chrono::milliseconds funding_time,
                                          const std::optional<protocol::Decimal> mark_price, const VenueTime ts_venue,
                                          const LocalTime ts_local) {
        return FundingRate(spec.id(), adapter::details::to_rate(rate), funding_time, adapter::details::exact_price(mark_price), ts_venue, ts_local);
    }

    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const scoof::bybit::PublicTrade& trade, const LocalTime ts_local) {
        const auto trade_price = price(spec, trade.price);
        const auto trade_size = quantity(spec, trade.size);
        if (!trade_price || !trade_size) {
            return std::nullopt;
        }
        const AggressorSide aggressor = trade.side == scoof::bybit::Side::Buy ? AggressorSide::Buyer : AggressorSide::Seller;
        return TradeTick::from(spec.id(), *trade_price, *trade_size, aggressor, trade.trade_id, trade.time, ts_local);
    }

    std::optional<Liquidation> to_liquidation(const InstrumentSpec& spec, const scoof::bybit::Liquidation& liquidation, const LocalTime ts_local) {
        const auto bankruptcy = price(spec, liquidation.price);
        const auto size = quantity(spec, liquidation.size);
        if (!bankruptcy || !size) {
            return std::nullopt;
        }
        const PositionSide side = liquidation.side == scoof::bybit::Side::Buy ? PositionSide::Long : PositionSide::Short;
        return Liquidation::from(spec.id(), side, *bankruptcy, *size, liquidation.time, ts_local);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::Kline& kline, const LocalTime ts_local) {
        if (!kline.confirm) {
            return std::nullopt;
        }
        return bar_of(spec, bar_type, kline, kline.end + std::chrono::milliseconds(1), ts_local);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::HistoricalKline& kline, const std::chrono::milliseconds interval,
                              const LocalTime ts_local) {
        return bar_of(spec, bar_type, kline, kline.start + interval, ts_local);
    }
}
