#pragma once

#include <chrono>
#include <string>

namespace scoof::ws {
    struct WSOptions final {
        std::chrono::milliseconds idle_timeout = std::chrono::seconds(10);
        // PEM CA certificates to trust instead of the system CA store and the built-in bundle,
        // e.g. only the roots a known server's certificate chains to. SSL_CERT_FILE and
        // SSL_CERT_DIR are ignored when this is set.
        std::string ca_certificates{};
    };
}
