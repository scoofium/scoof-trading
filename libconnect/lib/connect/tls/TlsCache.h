#pragma once

#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include <boost/asio/execution_context.hpp>
#include <boost/asio/ssl/context.hpp>

#include "connect/tls/TlsSetupError.h"

namespace scoof::tls {
    // The TLS contexts of the clients on one io_context, shared by those made with the same CA
    // settings, so that the CA store is loaded once rather than per client. Kept on the
    // io_context as an Asio service: boost::asio::use_service<TlsCache>(io) makes it on first
    // use, and it goes with the io_context.
    //
    // Changes to SSL_CERT_FILE or SSL_CERT_DIR made after the first client of a context
    // therefore do not apply to its later ones.
    class TlsCache final: public boost::asio::execution_context::service {
    public:
        using key_type = TlsCache;

        static inline boost::asio::execution_context::id id;

        explicit TlsCache(boost::asio::execution_context& context):
            service(context) {}

        // The TLS context for `ca_certificates` (empty for the system CA store), made on the
        // first call; failures are not kept, so a later client tries again. Any thread.
        [[nodiscard]]
        std::expected<std::shared_ptr<boost::asio::ssl::context>, TlsSetupError> get(std::string_view ca_certificates);

    private:
        void shutdown() override {}

        std::mutex _mutex;
        std::unordered_map<std::string, std::shared_ptr<boost::asio::ssl::context>> _contexts;
    };
}
