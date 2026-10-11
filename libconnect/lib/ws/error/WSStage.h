#pragma once

#include <cstdint>

namespace scoof::ws {
    // The step a connection was in.
    enum class WSStage: std::uint8_t {
        resolve,
        connect,
        tls_handshake,
        ws_handshake,
        open,
        closing, // close() was called on an open connection
    };
}
