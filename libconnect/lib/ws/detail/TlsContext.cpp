#include "TlsContext.h"

namespace scoof::ws::detail {
    namespace ssl = boost::asio::ssl;

    ssl::context make_tls_context() {
        ssl::context tls(ssl::context::tls_client);
        tls.set_verify_mode(ssl::verify_peer);
        tls.set_default_verify_paths(); // honours SSL_CERT_FILE / SSL_CERT_DIR
        // BoringSSL's built-in default is /etc/ssl/cert.pem, which most Linux distributions lack.
        boost::system::error_code ignored;
        tls.add_verify_path("/etc/ssl/certs", ignored);
        return tls;
    }
}
