#pragma once

#include <chrono>
#include <span>
#include <string>
#include <string_view>

#include "adapter/okx/protocol/msg/ChannelArg.h"

namespace scoof::okx {
    // The text frames to send on OKX's V5 WebSocket streams. `id`, if not empty, comes back in
    // the Event that answers the request: up to 32 letters and digits.

    // Subscribes to `channels`, e.g. from tickers_channel(). OKX takes up to 64 KB per request.
    [[nodiscard]]
    std::string subscribe(std::span<const ChannelArg> channels, std::string_view id = {});

    [[nodiscard]]
    std::string unsubscribe(std::span<const ChannelArg> channels, std::string_view id = {});

    // Keeps the connection open: OKX drops one that is quiet for 30 seconds. Text, not JSON,
    // answered with "pong".
    inline constexpr std::string_view PING = "ping";

    // The signature of a login at `timestamp`, a Unix time in seconds: HMAC-SHA256 of
    // "<timestamp>GET/users/self/verify" under the API secret, in base64.
    [[nodiscard]]
    std::string login_signature(std::string_view api_secret, std::chrono::seconds timestamp);

    // Logs in to the private stream; subscribe to private channels once the answer succeeds.
    // `timestamp` should be now: OKX refuses one more than 30 seconds off.
    [[nodiscard]]
    std::string login(std::string_view api_key, std::string_view api_secret, std::string_view passphrase, std::chrono::seconds timestamp, std::string_view id = {});
}
