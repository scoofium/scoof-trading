#include "net/HttpClient.h"

#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/use_awaitable.hpp>

#include "utils/Error.h"

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>


namespace core {
    boost::asio::awaitable<HttpClient::str_response> HttpClient::request() {
        str_response res;
        co_await http::async_read(stream(), m_flat_buffer, res);
        if (res[http::field::connection] == "close") {
            co_await close_connection();
            co_await open_connection();
        }

        co_return res;
    }

    HttpClient::ssl_stream &HttpClient::stream() {
        if (!m_stream.has_value()) {
            throw std::runtime_error("Connection is not opened");
        }

        return m_stream.value();
    }

    boost::asio::awaitable<void> HttpClient::open_connection() {
        auto resolver = boost::asio::use_awaitable_t<>::as_default_on(tcp::resolver(co_await net::this_coro::executor));
        auto ssl_resolver = boost::asio::use_awaitable_t<>::as_default_on(beast::tcp_stream(co_await net::this_coro::executor));

        auto& ssl_lowes_layer = beast::get_lowest_layer(ssl_resolver);
        ssl_lowes_layer.expires_never();

        // We construct the ssl stream from the already rebound tcp_stream.
        ssl_stream ssl_stream{ std::move(ssl_resolver), m_ctx};

        // Set SNI Hostname (many hosts need this to handshake successfully)
        if (!SSL_set_tlsext_host_name(ssl_stream.native_handle(), m_host.c_str())) {
            throw boost::system::system_error(static_cast<int>(::ERR_get_error()), net::error::get_ssl_category());
        }
        // Look up the domain name
        auto const results = co_await resolver.async_resolve(m_host, m_port);
        auto& lowes_layer = beast::get_lowest_layer(ssl_stream);
        lowes_layer.expires_never();
        // Make the connection on the IP address we get from a lookup
        co_await lowes_layer.async_connect(results);

        // Perform the SSL handshake
        co_await ssl_stream.async_handshake(ssl::stream_base::client);

        m_stream.emplace(std::move(ssl_stream));
    }

    boost::asio::awaitable<void> HttpClient::close_connection() {
        auto [ec] = co_await stream().async_shutdown(net::as_tuple(net::use_awaitable));
    }

    boost::asio::awaitable<HttpClient::str_response> HttpClient::get(const std::string &request) {
        // Set up an HTTP GET request message
        str_request http_req{http::verb::get, request, 11};
        co_return co_await get(std::move(http_req));
    }

    boost::asio::awaitable<HttpClient::str_response> HttpClient::get(str_request&& http_req) {
        http_req.set(http::field::host, m_host);

        co_await http::async_write(stream(), http_req);
        co_return co_await request();
    }

    boost::asio::awaitable<HttpClient::str_response> HttpClient::post(str_request &&http_req) {
        http_req.set(http::field::host, m_host);

        http_req.prepare_payload();
        // Send the HTTP request to the remote host
        co_await http::async_write(stream(), http_req);
        co_return co_await request();
    }

    boost::asio::awaitable<HttpClient> HttpClient::create(const std::string_view host, std::string_view _port) {
        auto name = std::string(host);
        auto port = std::string(_port);
        // The SSL context is required, and holds certificates
        ssl::context ctx{ssl::context::tlsv13_client};
        // Verify the remote server's certificate
        ctx.set_verify_mode(ssl::verify_none);

        co_return HttpClient(std::move(name), std::move(port), std::move(ctx));
    }
}