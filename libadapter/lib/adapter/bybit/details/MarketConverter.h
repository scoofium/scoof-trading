#pragma once

#include <chrono>
#include <optional>

#include "adapter/bybit/protocol/msg/Kline.h"
#include "adapter/bybit/protocol/msg/KlineHistory.h"
#include "adapter/bybit/protocol/msg/Liquidation.h"
#include "adapter/bybit/protocol/msg/OrderBookLevel.h"
#include "adapter/bybit/protocol/msg/PublicTrade.h"
#include "model/bar/Bar.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::adapter::bybit::details {
    // Bybit's market data as the model's, with every price and size at the instrument's
    // precision. Nothing for a value finer than the instrument allows, or a quantity below zero:
    // data that does not fit the instrument as loaded, which the caller counts and drops.

    [[nodiscard]]
    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const scoof::bybit::OrderBookLevel& bid, const scoof::bybit::OrderBookLevel& ask,
                                      VenueTime ts_venue, LocalTime ts_local);

    // A funding rate of `rate`, charged at `funding_time`, with the mark price as Bybit sends it,
    // finer than the tick if it is, or none if Bybit sends zero. It fits any instrument: a rate
    // has no precision of the instrument's.
    [[nodiscard]]
    FundingRate to_funding(const InstrumentSpec& spec, protocol::Decimal rate, std::chrono::milliseconds funding_time,
                                          std::optional<protocol::Decimal> mark_price, VenueTime ts_venue, LocalTime ts_local);

    // Bybit's side of a trade is the taker's, which is the aggressor.
    [[nodiscard]]
    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const scoof::bybit::PublicTrade& trade, LocalTime ts_local);

    // Bybit's side of a liquidation is the position's, Buy a long; its price the bankruptcy one,
    // at the tick, as Bybit sends it.
    [[nodiscard]]
    std::optional<Liquidation> to_liquidation(const InstrumentSpec& spec, const scoof::bybit::Liquidation& liquidation, LocalTime ts_local);

    // A closed kline as a bar of `bar_type`, which must outlive it, as a Bar refers to its type;
    // nothing for one still open. Its time is when it closed: the millisecond after its end.
    [[nodiscard]]
    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::Kline& kline, LocalTime ts_local);

    // A kline from the REST API, which lasts `interval`, as a bar of `bar_type`, timed as above.
    // Whether it has closed is the caller's to check: the REST API does not say.
    [[nodiscard]]
    std::optional<Bar> to_bar(const InstrumentSpec& spec, const BarType& bar_type, const scoof::bybit::HistoricalKline& kline, std::chrono::milliseconds interval,
                              LocalTime ts_local);
}
