#pragma once

#include <boost/asio/ssl/context.hpp>

namespace scoof::ws::detail {
    // A TLS client context that checks the server certificate against the system CA store:
    // the file named by SSL_CERT_FILE, else BoringSSL's default file, and the directories named
    // by SSL_CERT_DIR (':'-separated), else BoringSSL's default directory.
    //
    // Throws std::system_error when the context cannot be set up: a location named in the
    // environment is missing, a CA file cannot be loaded, or no CA location exists at all.
    //
    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    boost::asio::ssl::context make_tls_context();
}
