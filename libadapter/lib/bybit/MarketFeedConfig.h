#pragma once

#include <chrono>
#include <functional>
#include <vector>

#include "bybit/enums/Category.h"
#include "common/BackoffOptions.h"
#include "common/StreamOptions.h"
#include "ws/WSEndpoint.h"

namespace scoof::adapter::bybit {
    struct MarketFeedConfig final {
        // The instrument lists loaded at start, before any stream connects: what can be
        // subscribed to. Options are not modelled yet.
        std::vector<scoof::bybit::Category> categories{scoof::bybit::Category::Linear, scoof::bybit::Category::Inverse, scoof::bybit::Category::Spot};
        // Bybit's testnet rather than mainnet, for the streams' default endpoints.
        bool testnet = false;
        // Where each category's public stream is; Bybit's, see public_stream_endpoint(), if empty.
        std::function<ws::WSEndpoint(scoof::bybit::Category)> endpoint{};
        // For each stream's connection.
        StreamOptions stream{};
        // The delays between attempts to load the instrument lists, when one fails.
        BackoffOptions instrument_retry{.initial = std::chrono::seconds(1), .max = std::chrono::minutes(1)};
        // The time data is stamped as received with (ts_init); the system clock if empty.
        std::function<std::chrono::milliseconds()> clock{};
    };
}
