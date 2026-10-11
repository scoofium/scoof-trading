#pragma once

#include <functional>
#include <string_view>

#include "connect/ws/WSConnection.h"
#include "connect/ws/error/WSCloseInfo.h"

namespace scoof::ws {
    struct WSCallbacks final {
        // The TLS and WebSocket handshakes have completed. Sending may start here.
        std::function<void(WSConnection)> on_open{};
        // One whole message. The view is only valid for the duration of the call.
        std::function<void(WSConnection, std::string_view)> on_message{};
        // Called exactly once when the connection ends, cleanly or not, including a failed
        // connect. The reference is only valid for the duration of the call.
        std::function<void(const WSCloseInfo&)> on_close{};
    };
}
