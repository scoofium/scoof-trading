#pragma once

#include <chrono>
#include <functional>
#include <vector>

#include "adapter/common/Clock.h"
#include "adapter/common/stream/BackoffOptions.h"
#include "adapter/common/stream/StreamOptions.h"
#include "adapter/okx/feed/StreamKind.h"
#include "adapter/okx/protocol/enums/BookDepth.h"
#include "adapter/okx/protocol/enums/InstType.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::okx {
    struct MarketFeedConfig final {
        // The instrument lists loaded at start, before any stream connects: what can be
        // subscribed to. Margin is spot again, and options are not modelled yet.
        std::vector<scoof::okx::InstType> inst_types{scoof::okx::InstType::Spot, scoof::okx::InstType::Swap, scoof::okx::InstType::Futures};
        // The channel of the order books subscribe_book() keeps: "books", 400 levels, a snapshot
        // then the changes every 100 ms; or "books5", a snapshot of 5 levels every 100 ms. The
        // tick-by-tick channels need a login, which the public stream does not make, so OKX
        // refuses them; "bbo-tbt" is the quotes'.
        scoof::okx::BookDepth book_depth = scoof::okx::BookDepth::Books;
        // OKX's demo (paper trading) streams rather than the live ones, for the default endpoints.
        bool demo = false;
        // Where each stream is; OKX's, see public_stream_endpoint(), if empty.
        std::function<ws::WSEndpoint(StreamKind)> endpoint{};
        // For each stream's connection.
        StreamOptions stream{};
        // The delays between attempts to load the instrument lists, when one fails.
        BackoffOptions instrument_retry{.initial = std::chrono::seconds(1), .max = std::chrono::minutes(1)};
        // The time data is stamped as received with (ts_local); the system clock if empty.
        Clock clock{};
    };
}
