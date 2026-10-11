#pragma once

#include <cstdint>
#include <string>
#include <system_error>

#include "connect/ws/error/WSError.h"
#include "connect/ws/error/WSStage.h"

namespace scoof::ws {
    // How a connection ended.
    struct WSCloseInfo final {
        // Empty for a clean close: one close() asked for, or a close frame from the server
        // with a normal code or none. Otherwise one of errc.
        std::error_code error{};
        // The underlying Asio, Beast or BoringSSL error, for logging; empty when there was none.
        std::error_code cause{};
        // The step the connection was in when it ended.
        WSStage stage{WSStage::resolve};
        // The server's close frame: its code, 0 if it sent none or one without a code, and reason.
        std::uint16_t close_code{0};
        std::string close_reason{};
        // When the server declined the upgrade (errc::upgrade_declined): its HTTP response.
        unsigned http_status{0};
        std::string http_body{};
    };
}
