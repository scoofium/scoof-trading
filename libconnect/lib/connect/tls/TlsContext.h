#pragma once

#include <expected>
#include <string>
#include <string_view>

#include <boost/asio/ssl/context.hpp>
#include <boost/asio/ssl/stream.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/ssl/ssl_stream.hpp>

#include "connect/tls/TlsSetupError.h"

// TLS client setup shared by the ws and https clients; not part of either public API.
namespace scoof::tls {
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
    [[nodiscard]]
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
