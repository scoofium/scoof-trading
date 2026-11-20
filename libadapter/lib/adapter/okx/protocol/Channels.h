#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "adapter/okx/protocol/enums/BookDepth.h"
#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // What to subscribe to, for subscribe() and unsubscribe(). OKX serves each channel on one
    // of its streams, named for each below; a subscription sent to another stream fails.

    // Public stream.

    [[nodiscard]]
    inline ChannelArg tickers_channel(const std::string_view inst_id) {
        return {.channel = "tickers", .inst_id = std::string(inst_id)};
    }

    // Trades, the fills of one taker order merged into one.
    [[nodiscard]]
    inline ChannelArg trades_channel(const std::string_view inst_id) {
        return {.channel = "trades", .inst_id = std::string(inst_id)};
    }

    [[nodiscard]]
    inline ChannelArg book_channel(const BookDepth depth, const std::string_view inst_id) {
        return {.channel = std::string(to_string(depth)), .inst_id = std::string(inst_id)};
    }

    // A perpetual swap's funding rate.
    [[nodiscard]]
    inline ChannelArg funding_rate_channel(const std::string_view inst_id) {
        return {.channel = "funding-rate", .inst_id = std::string(inst_id)};
    }

    // The liquidations of every instrument of `inst_type`: SWAP, FUTURES, MARGIN or OPTION.
    inline constexpr std::string_view LIQUIDATION_ORDERS = "liquidation-orders";

    [[nodiscard]]
    inline ChannelArg liquidation_orders_channel(const InstType inst_type) {
        return {.channel = std::string(LIQUIDATION_ORDERS), .inst_type = std::string(to_string(inst_type))};
    }

    // Business stream.

    // Every trade, unmerged.
    [[nodiscard]]
    inline ChannelArg trades_all_channel(const std::string_view inst_id) {
        return {.channel = "trades-all", .inst_id = std::string(inst_id)};
    }

    // Candles of `bar`: "1s", "1m", "3m", "5m", "15m", "30m", "1H", "2H", "4H", "6H", "12H",
    // "1D", "2D", "3D", "1W", "1M", "3M"; or from 6H on, with "utc" appended, aligned to UTC
    // rather than Hong Kong time, e.g. "1Dutc".
    [[nodiscard]]
    inline ChannelArg candle_channel(const std::string_view bar, const std::string_view inst_id) {
        return {.channel = "candle" + std::string(bar), .inst_id = std::string(inst_id)};
    }

    // Private stream, after login. Each covers all instruments of `inst_type`, or of every
    // type when it is absent ("ANY").

    [[nodiscard]]
    inline ChannelArg orders_channel(const std::optional<InstType> inst_type = std::nullopt) {
        return {.channel = "orders", .inst_type = inst_type ? std::string(to_string(*inst_type)) : "ANY"};
    }

    [[nodiscard]]
    inline ChannelArg positions_channel(const std::optional<InstType> inst_type = std::nullopt) {
        return {.channel = "positions", .inst_type = inst_type ? std::string(to_string(*inst_type)) : "ANY"};
    }

    [[nodiscard]]
    inline ChannelArg account_channel() {
        return {.channel = "account"};
    }
}
