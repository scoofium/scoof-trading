#pragma once

#include <cstdint>
#include <string_view>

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

    // Its name, for saying where a connection failed.
    [[nodiscard]]
    constexpr std::string_view to_string(const WSStage stage) noexcept {
        switch (stage) {
            case WSStage::resolve:       return "resolve";
            case WSStage::connect:       return "connect";
            case WSStage::tls_handshake: return "TLS handshake";
            case WSStage::ws_handshake:  return "WebSocket handshake";
            case WSStage::open:          return "open";
            case WSStage::closing:       return "closing";
        }
        return "?";
    }
}
