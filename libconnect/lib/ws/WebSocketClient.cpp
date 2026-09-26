#include "WebSocketClient.h"

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/ssl.h>

namespace scoof::ws {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;

    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    static ssl::context make_tls_context() {
        ssl::context tls(ssl::context::tls_client);
        tls.set_verify_mode(ssl::verify_peer);
        tls.set_default_verify_paths(); // honours SSL_CERT_FILE / SSL_CERT_DIR
        // BoringSSL's built-in default is /etc/ssl/cert.pem, which most Linux distributions lack.
        boost::system::error_code ignored;
        tls.add_verify_path("/etc/ssl/certs", ignored);
        return tls;
    }

    struct WebSocketClient::Impl final {
        Impl():
            tls(make_tls_context()),
            stream(io, tls) {}

        asio::io_context io;
        ssl::context tls;
        beast::websocket::stream<beast::ssl_stream<beast::tcp_stream>> stream;
    };

    WebSocketClient::WebSocketClient():
        _impl(std::make_unique<Impl>()) {}

    WebSocketClient::~WebSocketClient() = default;

    void WebSocketClient::connect(const Endpoint& endpoint) {
        auto& stream = _impl->stream;
        auto& tls_stream = stream.next_layer();

        tcp::resolver resolver(_impl->io);
        beast::get_lowest_layer(stream).connect(resolver.resolve(endpoint.host, endpoint.port));

        // SNI, required by most hosts behind a CDN.
        if (!SSL_set_tlsext_host_name(tls_stream.native_handle(), endpoint.host.c_str())) {
            throw boost::system::system_error(static_cast<int>(ERR_get_error()), asio::error::get_ssl_category());
        }
        tls_stream.set_verify_callback(ssl::host_name_verification(endpoint.host));
        tls_stream.handshake(ssl::stream_base::client);

        stream.handshake(endpoint.host, endpoint.target);
    }

    void WebSocketClient::send(const std::string_view text) {
        _impl->stream.text(true);
        _impl->stream.write(asio::buffer(text));
    }

    std::string WebSocketClient::receive() {
        beast::flat_buffer buffer;
        _impl->stream.read(buffer);
        return beast::buffers_to_string(buffer.data());
    }

    void WebSocketClient::close() {
        boost::system::error_code ec;
        _impl->stream.close(beast::websocket::close_code::normal, ec);
        // Many servers drop TCP right after the close frame without a TLS close_notify;
        // the WebSocket session has ended cleanly by then, so that is not an error.
        if (ec && ec != ssl::error::stream_truncated) {
            throw boost::system::system_error(ec);
        }
    }
}
