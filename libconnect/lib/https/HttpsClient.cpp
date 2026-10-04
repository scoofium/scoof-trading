#include "HttpsClient.h"

#include <cassert>
#include <utility>

#include <boost/asio/post.hpp>

#include "detail/Session.h"
#include "io/detail/ContextImpl.h"
#include "tls/TlsContext.h"

namespace scoof::https {
    namespace asio = boost::asio;

    HttpsClient::HttpsClient(std::shared_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {
        ++_session->context().clients;
    }

    HttpsClient::~HttpsClient() {
        release();
    }

    HttpsClient::HttpsClient(HttpsClient&&) noexcept = default;

    HttpsClient& HttpsClient::operator=(HttpsClient&& other) noexcept {
        if (this != &other) {
            release();
            _session = std::move(other._session);
        }
        return *this;
    }

    void HttpsClient::release() noexcept {
        if (!_session) {
            return;
        }
        _session->abandon();
        --_session->context().clients;
        _session.reset(); // the handlers still pending keep the session until they have run
    }

    std::expected<HttpsClient, std::error_code> HttpsClient::create(const io::IOContext& context, HttpsEndpoint endpoint, HttpsOptions options) {
        auto& impl = io::detail::impl_of(context);
        auto tls = impl.tls_context(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }
        return HttpsClient(std::make_shared<detail::Session>(impl, std::move(endpoint), std::move(options), std::move(*tls)));
    }

    void HttpsClient::request(HttpsRequest request, HttpsHandler handler) const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->request(std::move(request), std::move(handler));
            return;
        }

        asio::post(_session->io(), [session = _session, request = std::move(request), handler = std::move(handler)]() mutable {
            session->request(std::move(request), std::move(handler));
        });
    }

    void HttpsConnection::request(HttpsRequest request, HttpsHandler handler) const {
        assert(_session->calling_back() && "an HttpsConnection used outside the handler it was passed to");
        _session->request(std::move(request), std::move(handler));
    }

    void HttpsConnection::close() const {
        assert(_session->calling_back() && "an HttpsConnection used outside the handler it was passed to");
        _session->close();
    }

    void HttpsClient::close() const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->close();
            return;
        }

        asio::post(_session->io(), [session = _session] {
            session->close();
        });
    }
}
