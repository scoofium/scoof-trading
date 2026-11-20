#include "connect/ws/WSClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "connect/io/details/ContextImpl.h"
#include "connect/tls/TlsCache.h"
#include "connect/tls/TlsSetupError.h"
#include "connect/ws/details/Session.h"
#include "connect/ws/error/WSError.h"

namespace scoof::ws {
    namespace asio = boost::asio;

    WSClient::WSClient(std::shared_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {}

    WSClient::~WSClient() = default;
    WSClient::WSClient(WSClient&&) noexcept = default;
    WSClient& WSClient::operator=(WSClient&&) noexcept = default;

    std::expected<WSClient, std::error_code> WSClient::connect(const io::IOContext& context, WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options) {
        auto& impl = io::detail::impl_of(context);
        auto tls = boost::asio::use_service<tls::TlsCache>(impl.io).get(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }

        WSClient client(std::make_shared<detail::Session>(impl, std::move(endpoint), std::move(callbacks), std::move(options)));
        asio::post(impl.io, [session = client._session.shared(), tls = std::move(*tls)]() mutable {
            session->connect(std::move(tls));
        });
        return client;
    }

    void WSClient::send(const std::string_view text) const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->send(text);
        } else {
            _session->stage(text);
        }
    }

    void WSClient::close() const {
        _session->request_close();
        asio::post(_session->io(), [session = _session.shared()] {
            session->close();
        });
    }
}
