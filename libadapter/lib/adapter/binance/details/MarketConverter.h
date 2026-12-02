#pragma once

#include <optional>

#include "adapter/binance/protocol/msg/AggTrade.h"
#include "adapter/binance/protocol/msg/BookTicker.h"
#include "adapter/binance/protocol/msg/ForceOrder.h"
#include "adapter/binance/protocol/msg/HistoricalKline.h"
#include "adapter/binance/protocol/msg/Kline.h"
#include "adapter/binance/protocol/msg/MarkPrice.h"
#include "model/bar/Bar.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::binance::details {
    // Binance's market data as the model's, with every price and size at the instrument's
    // precision. Nothing for a value finer than the instrument allows, or a quantity below zero:
    // data that does not fit the instrument as loaded, which the caller counts and drops.

    // Timed by the matching engine's change of the book.
    [[nodiscard]]
    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const scoof::binance::BookTicker& ticker, LocalTime ts_local);

    // An aggregate trade as one trade of its whole quantity, its id the aggregate's. The buyer
    // made it, so the seller took it: the taker is the aggressor.
    [[nodiscard]]
    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const scoof::binance::AggTrade& trade, LocalTime ts_local);

    // The funding rate of a mark price push, charged at its next funding time, with the mark
    // price as Binance sends it, finer than the tick if it is. Nothing for a contract with no
    // funding, a dated future. A rate has no precision of the instrument's, so fits any.
    [[nodiscard]]
    std::optional<FundingRate> to_funding(const InstrumentSpec& spec, const scoof::binance::MarkPrice& mark, LocalTime ts_local);

    // Binance's side of a liquidation is its order's, which closes the position: a sell
    // liquidates a long. Its price is the order's, the bankruptcy price, its size the order's
    // whole quantity, timed by its trade.
    [[nodiscard]]
    std::optional<Liquidation> to_liquidation(const InstrumentSpec& spec, const scoof::binance::ForceOrder& order, LocalTime ts_local);

    // A closed kline as a bar of `bar_type`, which must outlive it, as a Bar refers to its type;
    // nothing for one still open. Its time is when it closed: the millisecond after its end.
    [[nodiscard]]
    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::binance::Kline& kline, LocalTime ts_local);

    // A kline from the REST API as a bar of `bar_type`, timed as above. Whether it has closed is
    // the caller's to check: the REST API does not say.
    [[nodiscard]]
    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::binance::HistoricalKline& kline, LocalTime ts_local);
}
