#pragma once

#include <cstdint>
#include <system_error>
#include <type_traits>

namespace scoof::https {
    // Why a request failed, as reported in HttpsFailure::error, or why a client could not be
    // created. Compare against these instead of the Asio, Beast or BoringSSL error in
    // HttpsFailure::cause.
    enum class errc: std::uint8_t {
        resolve_failed = 1, // the host name could not be resolved
        connect_failed,     // no TCP connection to any of the resolved addresses
        tls_failed,         // the TLS handshake failed, e.g. the certificate was not trusted
        timeout,            // connecting, or the request and its response, took too long
        connection_lost,    // the connection broke before the whole response arrived
        protocol_error,     // the server's response was not valid HTTP
        response_too_large, // the response body exceeded HttpsOptions::max_response_size
        aborted,            // close() was called before the response arrived

        // TLS could not be set up, so the client was not created.
        tls_setup_failed,   // the TLS context could not be created or configured
        ca_file_not_found,  // SSL_CERT_FILE names a file that does not exist
        ca_dir_not_found,   // SSL_CERT_DIR names a directory that does not exist
        ca_file_invalid,    // the CA file could not be loaded, e.g. it holds no certificates
        no_ca_certificates, // no CA file or directory exists, and no CA bundle was built in
        ca_certificates_invalid, // HttpsOptions::ca_certificates holds no usable certificate
    };

    const std::error_category& https_category() noexcept;

    inline std::error_code make_error_code(const errc e) noexcept {
        return {static_cast<int>(e), https_category()};
    }
}

template<>
struct std::is_error_code_enum<scoof::https::errc>: std::true_type {};
