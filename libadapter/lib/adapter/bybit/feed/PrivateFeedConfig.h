#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "adapter/bybit/Environment.h"
#include "adapter/bybit/protocol/Topics.h"
#include "adapter/common/ApiCredentials.h"
#include "adapter/common/Clock.h"
#include "adapter/common/stream/StreamOptions.h"
#include "connect/ws/WSEndpoint.h"

namespace scoof::adapter::bybit {
    struct PrivateFeedConfig final {
        // The API key it logs in with; Bybit's keys have no passphrase.
        ApiCredentials credentials{};
        // Which of Bybit's systems, for the default endpoint; the key must be one of its.
        Environment environment = Environment::mainnet;
        // Where the private stream is; Bybit's, see private_stream_endpoint(), if empty.
        std::optional<ws::WSEndpoint> endpoint{};
        // The private topics subscribed to, of every category; private_topic() narrows one to a
        // category. "execution" rather than "execution.fast", whose fills lack the fees.
        std::vector<std::string> topics{std::string(scoof::bybit::ORDER_TOPIC), std::string(scoof::bybit::EXECUTION_TOPIC),
                                        std::string(scoof::bybit::POSITION_TOPIC), std::string(scoof::bybit::WALLET_TOPIC)};
        // How long an auth request stays valid from when it is made: Bybit refuses one that has
        // expired, so a little more than the time it takes to arrive.
        std::chrono::milliseconds auth_window = std::chrono::seconds(10);
        // For the stream's connection.
        StreamOptions stream{};
        // The time data is stamped as received with (ts_local), and auth requests expire from;
        // the system clock if empty.
        Clock clock{};
    };
}
