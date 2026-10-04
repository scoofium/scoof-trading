#pragma once

#include <cstdint>
#include <system_error>
#include <type_traits>

namespace scoof::ws {
    // Why a connection ended with an error, as reported in WSCloseInfo::error, or why a client
    // could not be created. Compare against these instead of the Asio, Beast or BoringSSL error
    // in WSCloseInfo::cause.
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

        // TLS could not be set up, so the client was not created.
        tls_setup_failed,   // the TLS context could not be created or configured
        ca_file_not_found,  // SSL_CERT_FILE names a file that does not exist
        ca_dir_not_found,   // SSL_CERT_DIR names a directory that does not exist
        ca_file_invalid,    // the CA file could not be loaded, e.g. it holds no certificates
        no_ca_certificates, // no CA file or directory exists, and no CA bundle was built in
        ca_certificates_invalid, // WSOptions::ca_certificates holds no usable certificate
    };

    const std::error_category& ws_category() noexcept;

    inline std::error_code make_error_code(const errc e) noexcept {
        return {static_cast<int>(e), ws_category()};
    }
}

template<>
struct std::is_error_code_enum<scoof::ws::errc>: std::true_type {};
