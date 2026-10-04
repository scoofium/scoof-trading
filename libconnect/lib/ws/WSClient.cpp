#include "WSClient.h"

#include <cassert>
#include <utility>

#include <boost/asio/post.hpp>

#include "detail/Session.h"
#include "io/detail/ContextImpl.h"

namespace scoof::ws {
    namespace asio = boost::asio;

    WSClient::WSClient(std::shared_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {
        ++_session->context().clients;
    }

    WSClient::~WSClient() {
        release();
    }

    WSClient::WSClient(WSClient&&) noexcept = default;

    WSClient& WSClient::operator=(WSClient&& other) noexcept {
        if (this != &other) {
            release();
            _session = std::move(other._session);
        }
        return *this;
    }

    void WSClient::release() noexcept {
        if (!_session) {
            return;
        }
        _session->abandon();
        --_session->context().clients;
        _session.reset(); // the handlers still pending keep the session until they have run
    }

    std::expected<WSClient, std::error_code> WSClient::connect(const io::IOContext& context, WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options) {
        auto& impl = io::detail::impl_of(context);
        auto tls = impl.tls_context(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }

        WSClient client(std::make_shared<detail::Session>(impl, std::move(endpoint), std::move(callbacks), std::move(options)));
        asio::post(impl.io, [session = client._session, tls = std::move(*tls)]() mutable {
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

    void WSConnection::send(const std::string_view text) const {
        assert(_session->calling_back() && "a WSConnection used outside the callback it was passed to");
        _session->send(text);
    }

    void WSConnection::close() const {
        assert(_session->calling_back() && "a WSConnection used outside the callback it was passed to");
        _session->request_close();
        asio::post(_session->io(), [session = _session->shared_from_this()] {
            session->close();
        });
    }

    void WSClient::close() const {
        _session->request_close();
        asio::post(_session->io(), [session = _session] {
            session->close();
        });
    }
}
