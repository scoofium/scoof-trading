#include "adapter/binance/details/MarketConverter.h"

#include <charconv>
#include <chrono>
#include <string_view>

#include "adapter/common/details/Decimals.h"

namespace scoof::adapter::binance::details {
    namespace {
        namespace api = scoof::binance;
        using adapter::details::price;
        using adapter::details::quantity;

        // A kline, pushed or from the REST API, as a bar closed the millisecond after its end.
        template<typename Kline>
        [[nodiscard]]
        std::optional<Bar> bar_of(const InstrumentSpec& spec, const BarType& bar_type, const Kline& kline, const LocalTime ts_local) {
            const auto open = price(spec, kline.open);
            const auto high = price(spec, kline.high);
            const auto low = price(spec, kline.low);
            const auto close = price(spec, kline.close);
            const auto volume = quantity(spec, kline.volume);
            if (!open || !high || !low || !close || !volume) {
                return std::nullopt;
            }
            return Bar::from(bar_type, *open, *high, *low, *close, *volume, kline.end + std::chrono::milliseconds(1), ts_local);
        }
    }

    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const api::BookTicker& ticker, const LocalTime ts_local) {
        const auto bid_price = price(spec, ticker.bid_price);
        const auto ask_price = price(spec, ticker.ask_price);
        const auto bid_size = quantity(spec, ticker.bid_size);
        const auto ask_size = quantity(spec, ticker.ask_size);
        if (!bid_price || !ask_price || !bid_size || !ask_size) {
            return std::nullopt;
        }
        return QuoteTick::from(spec.id(), *bid_price, *ask_price, *bid_size, *ask_size, ticker.time, ts_local);
    }

    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const api::AggTrade& trade, const LocalTime ts_local) {
        const auto trade_price = price(spec, trade.price);
        const auto trade_size = quantity(spec, trade.quantity);
        if (!trade_price || !trade_size) {
            return std::nullopt;
        }
        // The id as text, built inline, as it is for every trade.
        char id[24];
        const auto written = std::to_chars(std::begin(id), std::end(id), trade.id);
        const AggressorSide aggressor = trade.buyer_maker ? AggressorSide::Seller : AggressorSide::Buyer;
        return TradeTick::from(spec.id(), *trade_price, *trade_size, aggressor, std::string_view(id, written.ptr), trade.time, ts_local);
    }

    std::optional<FundingRate> to_funding(const InstrumentSpec& spec, const api::MarkPrice& mark, const LocalTime ts_local) {
        if (!mark.funding_rate || !mark.next_funding_time) {
            return std::nullopt;
        }
        return FundingRate(spec.id(), adapter::details::to_rate(*mark.funding_rate), *mark.next_funding_time, adapter::details::exact_price(mark.mark_price),
                           mark.event_time, ts_local);
    }

    std::optional<Liquidation> to_liquidation(const InstrumentSpec& spec, const api::ForceOrder& order, const LocalTime ts_local) {
        const auto bankruptcy = price(spec, order.price);
        const auto size = quantity(spec, order.quantity);
        if (!bankruptcy || !size) {
            return std::nullopt;
        }
        const PositionSide side = order.side == api::Side::Sell ? PositionSide::Long : PositionSide::Short;
        return Liquidation::from(spec.id(), side, *bankruptcy, *size, order.time, ts_local);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const api::Kline& kline, const LocalTime ts_local) {
        if (!kline.closed) {
            return std::nullopt;
        }
        return bar_of(spec, bar_type, kline, ts_local);
    }

    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const api::HistoricalKline& kline, const LocalTime ts_local) {
        return bar_of(spec, bar_type, kline, ts_local);
    }
}
