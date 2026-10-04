#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "okx/enums/BookDepth.h"
#include "okx/enums/InstType.h"
#include "okx/msg/ChannelArg.h"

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
    constexpr std::string_view book_channel_name(const BookDepth depth) noexcept {
        switch (depth) {
            case BookDepth::Bbo:          return "bbo-tbt";
            case BookDepth::Books5:       return "books5";
            case BookDepth::Books:        return "books";
            case BookDepth::Books50L2Tbt: return "books50-l2-tbt";
            case BookDepth::BooksL2Tbt:   return "books-l2-tbt";
        }
        return "books";
    }

    [[nodiscard]]
    inline ChannelArg book_channel(const BookDepth depth, const std::string_view inst_id) {
        return {.channel = std::string(book_channel_name(depth)), .inst_id = std::string(inst_id)};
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
