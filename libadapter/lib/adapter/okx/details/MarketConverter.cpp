#include "adapter/okx/details/MarketConverter.h"

#include "adapter/common/details/Decimals.h"
#include "adapter/okx/instrument/ContractSizing.h"

namespace scoof::adapter::okx::details {
    namespace {
        using adapter::details::Decimal;
        using adapter::details::price;
        using adapter::details::to_quantity;
    }

    std::optional<QuoteTick> to_quote(const Instrument& instrument, const scoof::okx::Book& book, const LocalTime ts_local) {
        const InstrumentSpec& spec = spec_of(instrument);
        if (book.bids.empty() || book.asks.empty()) {
            return std::nullopt;
        }
        const auto& bid = book.bids.front();
        const auto& ask = book.asks.front();
        const auto bid_price = price(spec, bid.price);
        const auto ask_price = price(spec, ask.price);
        const auto bid_size = quantity_of(instrument, bid.size);
        const auto ask_size = quantity_of(instrument, ask.size);
        if (!bid_price || !ask_price || !bid_size || !ask_size) {
            return std::nullopt;
        }
        return QuoteTick(spec.id(), spec.price_precision(), spec.size_precision(), bid_price->raw(), ask_price->raw(), bid_size->raw(), ask_size->raw(), book.ts,
                         ts_local);
    }

    std::optional<FundingRate> to_funding(const InstrumentSpec& spec, const scoof::okx::FundingRate& funding, const LocalTime ts_local) {
        if (!funding.funding_rate) {
            return std::nullopt;
        }
        return FundingRate(spec.id(), adapter::details::to_rate(*funding.funding_rate), funding.funding_time, std::nullopt, funding.ts, ts_local);
    }

    std::optional<TradeTick> to_trade(const Instrument& instrument, const scoof::okx::Trade& trade, const LocalTime ts_local) {
        const InstrumentSpec& spec = spec_of(instrument);
        const auto trade_price = price(spec, trade.price);
        const auto trade_size = quantity_of(instrument, trade.size);
        if (!trade_price || !trade_size) {
            return std::nullopt;
        }
        const AggressorSide aggressor = trade.side == scoof::okx::Side::Buy ? AggressorSide::Buyer : AggressorSide::Seller;
        return TradeTick::from(spec.id(), *trade_price, *trade_size, aggressor, trade.trade_id, trade.ts, ts_local);
    }

    std::optional<Bar> to_bar(const Instrument& instrument, const BarType& bar_type, const scoof::okx::Candle& candle, const std::chrono::milliseconds interval,
                              const LocalTime ts_local) {
        const InstrumentSpec& spec = spec_of(instrument);
        const auto open = price(spec, candle.open);
        const auto high = price(spec, candle.high);
        const auto low = price(spec, candle.low);
        const auto close = price(spec, candle.close);
        // A contract's volume in contracts is volume_ccy's in its base currency.
        const Decimal traded = contract_size_of(instrument) ? candle.volume_ccy : candle.volume;
        const auto exact = to_quantity(traded);
        if (!open || !high || !low || !close || !exact) {
            return std::nullopt;
        }
        const auto volume = rescale(*exact, spec.size_precision());
        if (!volume) {
            return std::nullopt;
        }
        return Bar::from(bar_type, *open, *high, *low, *close, *volume, candle.start + interval, ts_local);
    }
}
