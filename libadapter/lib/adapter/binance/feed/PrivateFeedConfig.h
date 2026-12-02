#pragma once

#include <chrono>
#include <functional>
#include <string_view>

#include "adapter/binance/Environment.h"
#include "adapter/common/ApiCredentials.h"
#include "adapter/common/Clock.h"
#include "adapter/common/stream/StreamOptions.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::binance {
    struct PrivateFeedConfig final {
        // The API key the stream's listen key is asked for with; Binance's keys have no
        // passphrase, and the listen key needs no signature.
        ApiCredentials credentials{};
        // Which of Binance's systems, for the default endpoint; the key must be one of its.
        Environment environment = Environment::mainnet;
        // Where the user data stream of a listen key is; Binance's, see
        // private_stream_endpoint(), if empty.
        std::function<ws::WSEndpoint(std::string_view listen_key)> endpoint{};
        // How often the listen key is kept alive while connected: Binance lets it expire 60
        // minutes after it was made or last kept alive, and advises every 30.
        std::chrono::milliseconds keepalive = std::chrono::minutes(30);
        // For the stream's connection.
        StreamOptions stream{};
        // The time data is stamped as received with (ts_local); the system clock if empty.
        Clock clock{};
    };
}
