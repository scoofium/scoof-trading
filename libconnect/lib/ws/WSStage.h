#pragma once

namespace scoof::ws {
    // The step a connection was in.
    enum class WSStage {
        setup, // setting up TLS, before connecting
        resolve,
        connect,
        tls_handshake,
        ws_handshake,
        open,
        closing, // close() was called on an open connection
    };
}