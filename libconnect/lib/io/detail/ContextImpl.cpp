#include "ContextImpl.h"

#include <mutex>
#include <string>
#include <utility>

#include "tls/TlsContext.h"

namespace scoof::io::detail {
    namespace asio = boost::asio;

    std::expected<std::shared_ptr<asio::ssl::context>, tls::TlsSetupError> ContextImpl::tls_context(const std::string_view ca_certificates) {
        const std::lock_guard lock(tls_mutex);
        if (const auto it = tls_contexts.find(std::string(ca_certificates)); it != tls_contexts.end()) {
            return it->second;
        }

        // Made under the lock, so that clients made at once load the CA store only once.
        auto made = tls::make_tls_context(ca_certificates);
        if (!made) {
            return std::unexpected(made.error());
        }
        auto shared = std::make_shared<asio::ssl::context>(std::move(*made));
        tls_contexts.emplace(std::string(ca_certificates), shared);
        return shared;
    }
}
