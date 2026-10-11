#pragma once

#include <chrono>
#include <optional>
#include <string_view>

#include "adapter/okx/instrument/ContractSizes.h"
#include "model/bar/Bar.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "protocol/okx/msg/Book.h"
#include "protocol/okx/msg/Candle.h"
#include "protocol/okx/msg/Trade.h"

namespace scoof::adapter::okx::details {
    // OKX's market data as the model's, with every price and size at the instrument's
    // precision, and sizes of linear contracts in the base currency, see ContractSizes. Nothing
    // for a value finer than the instrument allows, or a side of the book that is empty: data
    // that does not fit the instrument as loaded, which the caller counts and drops.

    // The best bid and ask of `book`, a push of "bbo-tbt" or any book channel's snapshot.
    [[nodiscard]]
    std::optional<QuoteTick> to_quote(const InstrumentSpec& spec, const ContractSizes& sizes, std::string_view inst_id, const scoof::okx::Book& book,
                                      std::chrono::milliseconds ts_init);

    // OKX's side of a trade is the taker's, which is the aggressor.
    [[nodiscard]]
    std::optional<TradeTick> to_trade(const InstrumentSpec& spec, const ContractSizes& sizes, const scoof::okx::Trade& trade, std::chrono::milliseconds ts_init);

    // `candle`, which lasts `interval`, as a bar of `bar_type`, which must outlive it; timed
    // when it closed. Whether it has closed is the caller's to check. Its volume is in the
    // base currency, or in contracts for inverse ones, rounded to the size precision: OKX's
    // volumes may be finer than an order's size.
    [[nodiscard]]
    std::optional<Bar> to_bar(const InstrumentSpec& spec, const ContractSizes& sizes, std::string_view inst_id, const BarType& bar_type,
                              const scoof::okx::Candle& candle, std::chrono::milliseconds interval, std::chrono::milliseconds ts_init);
}
