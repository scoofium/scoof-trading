#include "HttpsClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "detail/Session.h"
#include "tls/TlsContext.h"

namespace scoof::https {
    namespace asio = boost::asio;

    HttpsClient::HttpsClient(std::unique_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {}

    HttpsClient::~HttpsClient() = default;
    HttpsClient::HttpsClient(HttpsClient&&) noexcept = default;
    HttpsClient& HttpsClient::operator=(HttpsClient&&) noexcept = default;

    std::expected<HttpsClient, std::error_code> HttpsClient::create(HttpsEndpoint endpoint, HttpsOptions options) {
        auto tls = tls::make_tls_context(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }
        return HttpsClient(std::make_unique<detail::Session>(std::move(endpoint), std::move(options), std::move(*tls)));
    }

    void HttpsClient::request(HttpsRequest request, HttpsHandler handler) const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->request(std::move(request), std::move(handler));
            return;
        }

        asio::post(_session->io(), [session = _session.get(), request = std::move(request), handler = std::move(handler)]() mutable {
            session->request(std::move(request), std::move(handler));
        });
    }

    void HttpsClient::close() const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->close();
            return;
        }

        asio::post(_session->io(), [session = _session.get()] {
            session->close();
        });
    }

    void HttpsClient::run() const {
        _session->io().restart();
        _session->io().run();
    }

    std::size_t HttpsClient::poll() const {
        _session->io().restart();
        return _session->io().poll();
    }

    void HttpsClient::stop() const {
        _session->io().stop();
    }
}
