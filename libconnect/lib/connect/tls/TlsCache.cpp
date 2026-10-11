#include "connect/tls/TlsCache.h"

#include <utility>

#include "connect/tls/TlsContext.h"

namespace scoof::tls {
    std::expected<std::shared_ptr<boost::asio::ssl::context>, TlsSetupError> TlsCache::get(const std::string_view ca_certificates) {
        const std::lock_guard lock(_mutex);
        if (const auto it = _contexts.find(std::string(ca_certificates)); it != _contexts.end()) {
            return it->second;
        }

        // Made under the lock, so that clients made at once load the CA store only once.
        auto made = make_tls_context(ca_certificates);
        if (!made) {
            return std::unexpected(made.error());
        }
        auto shared = std::make_shared<boost::asio::ssl::context>(std::move(*made));
        _contexts.emplace(std::string(ca_certificates), shared);
        return shared;
    }
}
