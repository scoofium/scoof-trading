#pragma once

#include <chrono>
#include <cstddef>
#include <string>

namespace scoof::https {
    struct HttpsOptions final {
        // Speaks HTTP over TLS. Off, plain HTTP over TCP, for a server on a network trusted not
        // to read or change what goes by, such as a QuestDB beside the program: the CA settings
        // below are then not used, and the default port of the Host header is 80.
        bool tls = true;
        // Connecting and the TLS handshake together; resolving keeps the system's own timeout.
        std::chrono::milliseconds connect_timeout = std::chrono::seconds(10);
        // Writing one request and reading its whole response.
        std::chrono::milliseconds request_timeout = std::chrono::seconds(10);
        // A larger response body fails the request with errc::response_too_large.
        std::size_t max_response_size = 8 * 1024 * 1024;
        // Sent with every request that does not set its own User-Agent header.
        std::string user_agent = "scoof";
        // PEM CA certificates to trust instead of the system CA store and the built-in bundle,
        // e.g. only the roots a known server's certificate chains to. SSL_CERT_FILE and
        // SSL_CERT_DIR are ignored when this is set.
        std::string ca_certificates{};
    };
}
