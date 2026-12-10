#include "connect/https/HttpsClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "connect/https/details/Session.h"
#include "connect/https/error/HttpsError.h"
#include "connect/io/details/ContextImpl.h"
#include "connect/tls/TlsCache.h"
#include "connect/tls/TlsSetupError.h"

namespace scoof::https {
    namespace asio = boost::asio;

    HttpsClient::HttpsClient(std::shared_ptr<detail::Session> session) noexcept:
        _session(std::move(session)) {}

    HttpsClient::~HttpsClient() = default;
    HttpsClient::HttpsClient(HttpsClient&&) noexcept = default;
    HttpsClient& HttpsClient::operator=(HttpsClient&&) noexcept = default;

    std::expected<HttpsClient, std::error_code> HttpsClient::create(const io::IOContext& context, HttpsEndpoint endpoint, HttpsOptions options) {
        auto& impl = io::detail::impl_of(context);
        if (!options.tls) {
            return HttpsClient(std::make_shared<detail::Session>(impl, std::move(endpoint), std::move(options), nullptr));
        }
        return boost::asio::use_service<tls::TlsCache>(impl.io)
            .get(options.ca_certificates)
            .transform([&](auto&& ssl) {
                return HttpsClient(std::make_shared<detail::Session>(impl, std::move(endpoint), std::move(options), std::forward<decltype(ssl)>(ssl)));
            })
            .transform_error([](const auto& error) { return make_error_code(tls::to_errc<errc>(error.failure)); });
    }

    void HttpsClient::request(HttpsRequest request, HttpsHandler handler) const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->request(std::move(request), std::move(handler));
            return;
        }

        asio::post(_session->io(), [session = _session.shared(), request = std::move(request), handler = std::move(handler)]() mutable {
            session->request(std::move(request), std::move(handler));
        });
    }

    void HttpsClient::close() const {
        if (_session->io().get_executor().running_in_this_thread()) {
            _session->close();
            return;
        }

        asio::post(_session->io(), [session = _session.shared()] {
            session->close();
        });
    }
}
