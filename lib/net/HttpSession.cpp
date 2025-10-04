#include "net/HttpSession.h"

#include <iostream>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/asio/as_tuple.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/use_awaitable.hpp>

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>


namespace core {
    boost::asio::awaitable<HttpSession::str_response> HttpSession::request() {
        beast::flat_buffer b;
        str_response res;
        co_await http::async_read(m_stream, b, res);
        co_return res;
    }

    boost::asio::awaitable<HttpSession::str_response> HttpSession::get(const std::string &request) {
        // Set up an HTTP GET request message
        str_request http_req{http::verb::get, request, 11};
        co_return co_await get(std::move(http_req));
    }

    boost::asio::awaitable<HttpSession::str_response> HttpSession::get(str_request&& http_req) {
        http_req.set(http::field::host, m_host);

        // Set the timeout.
        beast::get_lowest_layer(m_stream)
            .expires_after(std::chrono::seconds(30));
        // Send the HTTP request to the remote host
        co_await http::async_write(m_stream, http_req);
        auto res = co_await request();
        co_return res;
    }

    boost::asio::awaitable<HttpSession> HttpSession::create(std::string&& host, const std::string& port) {
        auto resolver = boost::asio::use_awaitable_t<>::as_default_on(tcp::resolver(co_await net::this_coro::executor));
        auto ssl_resolver = boost::asio::use_awaitable_t<>::as_default_on(beast::tcp_stream(co_await net::this_coro::executor));

        // The SSL context is required, and holds certificates
        ssl::context ctx{ssl::context::tlsv13_client};
        // Verify the remote server's certificate
        ctx.set_verify_mode(ssl::verify_none);
        // We construct the ssl stream from the already rebound tcp_stream.
        ssl_stream stream{ std::move(ssl_resolver), ctx};

        // Set SNI Hostname (many hosts need this to handshake successfully)
        if (!SSL_set_tlsext_host_name(stream.native_handle(), host.c_str())) {
            throw boost::system::system_error(static_cast<int>(::ERR_get_error()), net::error::get_ssl_category());
        }
        // Look up the domain name
        auto const results = co_await resolver.async_resolve(host, port);

        // Set the timeout.
        beast::get_lowest_layer(stream)
            .expires_after(std::chrono::seconds(30));

        // Make the connection on the IP address we get from a lookup
        co_await beast::get_lowest_layer(stream)
            .async_connect(results);

        // Perform the SSL handshake
        co_await stream.async_handshake(ssl::stream_base::client);

        co_return HttpSession(std::move(host), std::move(stream), std::move(ctx));
    }
}