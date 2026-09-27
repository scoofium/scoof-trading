#pragma once

#include <cstdint>
#include <system_error>
#include <type_traits>

namespace scoof::ws {
    // Why a connection ended with an error, as reported in CloseInfo::error. Compare against
    // these instead of the Asio, Beast or BoringSSL error in CloseInfo::cause.
    enum class errc: std::uint8_t {
        resolve_failed = 1, // the host name could not be resolved
        connect_failed,     // no TCP connection to any of the resolved addresses
        tls_failed,         // the TLS handshake failed, e.g. the certificate was not trusted
        upgrade_declined,   // the server answered the upgrade request with an HTTP error
        handshake_failed,   // the WebSocket handshake failed for any other reason
        timeout,            // a handshake took too long, or the open connection went silent
        closed_by_server,   // the server sent a close frame with a code other than normal
        connection_lost,    // the connection broke without a close frame
        protocol_error,     // the server broke the WebSocket protocol
        aborted,            // close() was called before the connection was open
    };

    const std::error_category& ws_category() noexcept;

    inline std::error_code make_error_code(const errc e) noexcept {
        return {static_cast<int>(e), ws_category()};
    }
}

template<>
struct std::is_error_code_enum<scoof::ws::errc>: std::true_type {};
