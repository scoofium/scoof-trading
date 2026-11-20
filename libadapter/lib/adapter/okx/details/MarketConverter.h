#pragma once

#include <chrono>
#include <optional>
#include <string_view>

#include "adapter/okx/protocol/msg/Book.h"
#include "adapter/okx/protocol/msg/Candle.h"
#include "adapter/okx/protocol/msg/FundingRate.h"
#include "adapter/okx/protocol/msg/LiquidationOrder.h"
#include "adapter/okx/protocol/msg/Trade.h"
#include "model/bar/Bar.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/liquidation/Liquidation.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace scoof::adapter::okx::details {
    // OKX's market data as the model's, with every price and size at the instrument's
    // precision, and sizes of contracts in the base currency, see ContractSizing.h. Nothing
    // for a value finer than the instrument allows, or a side of the book that is empty: data
    // that does not fit the instrument as loaded, which the caller counts and drops.

    // The best bid and ask of `book`, a push of "bbo-tbt" or any book channel's snapshot.
    [[nodiscard]]
    std::optional<QuoteTick> to_quote(const Instrument& instrument, const scoof::okx::Book& book, LocalTime ts_local);

    // The rate of the current period, charged at its funding time; OKX's funding channel gives
    // no mark price. Nothing for a push without a rate.
    [[nodiscard]]
    std::optional<FundingRate> to_funding(const InstrumentSpec& spec, const scoof::okx::FundingRate& funding, LocalTime ts_local);

    // OKX's side of a trade is the taker's, which is the aggressor.
    [[nodiscard]]
    std::optional<TradeTick> to_trade(const Instrument& instrument, const scoof::okx::Trade& trade, LocalTime ts_local);

    // A position OKX liquidated, of a swap or a future: its side is posSide's, or in one-way
    // mode the other of the closing order's; its size, in contracts, in the base currency.
    // Nothing for one without a bankruptcy price or a side, as some of margin are pushed.
    [[nodiscard]]
    std::optional<Liquidation> to_liquidation(const Instrument& instrument, const scoof::okx::LiquidationDetail& liquidation, LocalTime ts_local);

    // `candle`, which lasts `interval`, as a bar of `bar_type`, which must outlive it; timed
    // when it closed. Whether it has closed is the caller's to check. Its volume is in the
    // base currency, rounded to the size precision: OKX's volumes may be finer than an order's
    // size.
    [[nodiscard]]
    std::optional<Bar> to_bar(const Instrument& instrument, const BarType& bar_type, const scoof::okx::Candle& candle, std::chrono::milliseconds interval,
                              LocalTime ts_local);
}
