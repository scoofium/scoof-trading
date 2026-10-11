#pragma once

#include <string>

namespace scoof::okx {
    // A channel and what of it: what a subscription names, and what a push or an event is about.
    // Fields a channel does not take are empty.
    struct ChannelArg final {
        std::string channel{};     // e.g. "tickers", "books5", "candle1m", "orders"
        std::string inst_id{};     // e.g. "BTC-USDT-SWAP"
        std::string inst_type{};   // private channels: "SPOT", ..., or "ANY"
        std::string inst_family{}; // e.g. "BTC-USD"
        std::string uid{};         // private pushes: the account's user id
    };
}
