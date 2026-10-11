#pragma once

#include <optional>
#include <vector>

#include "common/ApiCredentials.h"
#include "common/Clock.h"
#include "common/stream/StreamOptions.h"
#include "okx/Channels.h"
#include "okx/msg/ChannelArg.h"
#include "ws/WSEndpoint.h"

namespace scoof::adapter::okx {
    struct PrivateFeedConfig final {
        // The API key it logs in with, with its passphrase.
        ApiCredentials credentials{};
        // OKX's demo (paper trading) stream rather than the live one, for the default endpoint;
        // a demo key logs in only there.
        bool demo = false;
        // Where the private stream is; OKX's, see private_stream_endpoint(), if empty.
        std::optional<ws::WSEndpoint> endpoint{};
        // The private channels subscribed to: of every instrument type by default. Only the
        // channel and the instrument type of each are sent.
        std::vector<scoof::okx::ChannelArg> channels{scoof::okx::orders_channel(), scoof::okx::positions_channel(), scoof::okx::account_channel()};
        // For the stream's connection.
        StreamOptions stream{};
        // The time data is stamped as received with (ts_init), and logins are made at; the
        // system clock if empty.
        Clock clock{};
    };
}
