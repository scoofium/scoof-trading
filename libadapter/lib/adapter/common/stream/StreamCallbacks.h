#pragma once

#include <chrono>
#include <functional>
#include <string_view>

#include "connect/ws/error/WSCloseInfo.h"

namespace scoof::adapter {
    // What a StreamConnection tells its owner, on the loop's thread.
    struct StreamCallbacks final {
        // Connected, and logged in when the protocol logs in; the subscriptions are being sent
        // again. State kept from an earlier connection, such as order books, is stale.
        std::function<void()> on_connected{};
        // Every frame received; the view is valid only during the call.
        std::function<void(std::string_view frame)> on_message{};
        // The connection ended, or could not be made; the next attempt follows after `retry_in`,
        // unless the connection was stopped.
        std::function<void(const ws::WSCloseInfo& info, std::chrono::milliseconds retry_in)> on_disconnected{};
        // The venue has no `topic`, as found by refused(): it is subscribed to no more.
        std::function<void(std::string_view topic)> on_refused{};
    };
}
