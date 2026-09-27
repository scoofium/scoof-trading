#pragma once

#include <expected>
#include <system_error>

#include <boost/asio/ssl/context.hpp>

namespace scoof::ws::detail {
    // Why a TLS context could not be set up.
    struct TlsSetupError final {
        std::error_code error; // one of errc
        std::error_code cause; // the underlying BoringSSL or file system error
    };

    // A TLS client context that checks the server certificate against the system CA store:
    // the file named by SSL_CERT_FILE, else BoringSSL's default file, and the directories named
    // by SSL_CERT_DIR (':'-separated), else BoringSSL's default directory.
    //
    // Fails, rather than throwing, when the context cannot be created, a location named in the
    // environment is missing, the CA file cannot be loaded, or no CA location exists at all.
    //
    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    std::expected<boost::asio::ssl::context, TlsSetupError> make_tls_context();
}
