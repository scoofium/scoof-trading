#include "WSClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "detail/Session.h"

namespace scoof::ws {
    namespace asio = boost::asio;

    WSClient::WSClient(WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options):
        _session(std::make_unique<detail::Session>(std::move(endpoint), std::move(callbacks), std::move(options))) {}

    WSClient::~WSClient() = default;
    WSClient::WSClient(WSClient&&) noexcept = default;
    WSClient& WSClient::operator=(WSClient&&) noexcept = default;

    std::expected<WSClient, std::error_code> WSClient::connect(WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options) {
        auto tls = tls::make_tls_context(options.ca_certificates);
        if (!tls) {
            return std::unexpected(make_error_code(tls::to_errc<errc>(tls.error().failure)));
        }

        WSClient client(std::move(endpoint), std::move(callbacks), std::move(options));
        asio::post(client._session->io(), [session = client._session.get(), tls = std::move(tls)]() mutable {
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
        asio::post(_session->io(), [session = _session.get()] {
            session->close();
        });
    }

    void WSClient::run() const {
        _session->io().restart();
        _session->io().run();
    }

    std::size_t WSClient::poll() const {
        _session->io().restart();
        return _session->io().poll();
    }

    void WSClient::stop() const {
        _session->io().stop();
    }
}
