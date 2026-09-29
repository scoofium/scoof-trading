#include "WSClient.h"

#include <utility>

#include <boost/asio/post.hpp>

#include "detail/Session.h"

namespace scoof::ws {
    namespace asio = boost::asio;

    WSClient::WSClient():
        _session(std::make_unique<detail::Session>()) {}

    WSClient::~WSClient() = default;

    void WSClient::connect(WSEndpoint endpoint, WSCallbacks callbacks, const WSOptions options) const {
        // Loading the CA store reads files, so it happens here rather than on the event loop.
        auto tls = detail::make_tls_context(options.ca_certificates);
        asio::post(_session->io(), [session = _session.get(), tls = std::move(tls), endpoint = std::move(endpoint), callbacks = std::move(callbacks), options]() mutable {
            session->connect(std::move(tls), std::move(endpoint), std::move(callbacks), options);
        });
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
