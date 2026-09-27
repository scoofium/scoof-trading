#pragma once

#include <boost/asio/ssl/context.hpp>

namespace scoof::ws::detail {
    // A TLS client context that checks the server certificate against the system CA store.
    //
    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    boost::asio::ssl::context make_tls_context();
}
