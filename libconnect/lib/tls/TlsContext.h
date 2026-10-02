#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <boost/asio/ssl/context.hpp>
#include <boost/asio/ssl/stream.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>

// TLS client setup shared by the ws and https clients. Each client maps TlsSetupFailure to
// its own error codes, so this is not part of either public API.
namespace scoof::tls {
    // Why a TLS context could not be set up.
    enum class TlsSetupFailure: std::uint8_t {
        context_failed,          // the context could not be created or configured
        ca_file_not_found,       // SSL_CERT_FILE names a file that does not exist
        ca_dir_not_found,        // SSL_CERT_DIR names a directory that does not exist
        ca_file_invalid,         // the CA file could not be loaded, e.g. it holds no certificates
        no_ca_certificates,      // no CA file or directory exists, and no CA bundle was built in
        ca_certificates_invalid, // the pinned PEM certificates hold no usable certificate
    };

    struct TlsSetupError final {
        TlsSetupFailure failure;
        std::error_code cause; // the underlying BoringSSL or file system error
    };

    // The client error code `failure` is reported as; each client's errc has these members.
    template<typename Errc>
    [[nodiscard]]
    constexpr Errc to_errc(const TlsSetupFailure failure) noexcept {
        switch (failure) {
            case TlsSetupFailure::context_failed:          return Errc::tls_setup_failed;
            case TlsSetupFailure::ca_file_not_found:       return Errc::ca_file_not_found;
            case TlsSetupFailure::ca_dir_not_found:        return Errc::ca_dir_not_found;
            case TlsSetupFailure::ca_file_invalid:         return Errc::ca_file_invalid;
            case TlsSetupFailure::no_ca_certificates:      return Errc::no_ca_certificates;
            case TlsSetupFailure::ca_certificates_invalid: return Errc::ca_certificates_invalid;
        }
        std::unreachable();
    }

    // A TLS client context that checks the server certificate against `ca_certificates` (PEM)
    // when it is not empty, else against the system CA store: the file named by SSL_CERT_FILE,
    // else BoringSSL's default file, and the directories named by SSL_CERT_DIR (':'-separated),
    // else BoringSSL's default directory. When none of those exist, as on Windows, the
    // built-in CA bundle is used.
    //
    // Fails, rather than throwing, when the context cannot be created, `ca_certificates` or the
    // CA file cannot be loaded, a location named in the environment is missing, or no CA
    // certificates are available at all.
    //
    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    std::expected<boost::asio::ssl::context, TlsSetupError> make_tls_context(std::string_view ca_certificates = {});

    // Prepares a newly connected client stream for its handshake with `host`: sends the name
    // with SNI, which most hosts behind a CDN require, checks the certificate is issued for it,
    // and turns off Nagle's algorithm. Without that, a small write that follows another before
    // the server has acknowledged it (the request right after the handshake, or back-to-back
    // messages) waits for the server's delayed ACK, up to 40 ms on Linux.
    // `host` must outlive the handshake. Fails only when BoringSSL cannot take the name.
    [[nodiscard]]
    boost::system::error_code prepare_client_stream(boost::beast::ssl_stream<boost::beast::tcp_stream>& stream, const std::string& host);
}
