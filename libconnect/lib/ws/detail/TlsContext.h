#pragma once

#include <expected>
#include <string_view>
#include <system_error>

#include <boost/asio/ssl/context.hpp>

namespace scoof::ws::detail {
    // Why a TLS context could not be set up.
    struct TlsSetupError final {
        std::error_code error; // one of errc
        std::error_code cause; // the underlying BoringSSL or file system error
    };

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
}
