#pragma once

#include <functional>
#include <string_view>

#include "WSCloseInfo.h"

namespace scoof::ws {
    struct WSCallbacks final {
        // The TLS and WebSocket handshakes have completed; send() may be used from now on.
        std::function<void()> on_open;
        // One whole message. The view is only valid for the duration of the call.
        std::function<void(std::string_view)> on_message;
        // Called exactly once when the connection ends, cleanly or not, including a failed
        // connect. The reference is only valid for the duration of the call.
        std::function<void(const WSCloseInfo&)> on_close;
    };
}
