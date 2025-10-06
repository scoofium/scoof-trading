#include "WebSocketClient.h"

#include <boost/beast/core.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <boost/asio/spawn.hpp>
#include <boost/asio/ssl.hpp>

#include <cstdlib>
#include <string>

namespace beast = boost::beast;         // from <boost/beast.hpp>
namespace http = beast::http;           // from <boost/beast/http.hpp>
namespace websocket = beast::websocket; // from <boost/beast/websocket.hpp>
namespace net = boost::asio;            // from <boost/asio.hpp>
namespace ssl = boost::asio::ssl;       // from <boost/asio/ssl.hpp>
using tcp = boost::asio::ip::tcp;       // from <boost/asio/ip/tcp.hpp>

boost::asio::awaitable<beast::flat_buffer> WebSocketClient::send(const std::string_view url, const std::string_view request) {
    co_await m_ws.async_handshake(m_host, url);
    co_await m_ws.async_write(net::buffer(request));

    co_return co_await read();
}

boost::asio::awaitable<beast::flat_buffer> WebSocketClient::read() {
    beast::flat_buffer buffer;
    // Read a message into our buffer
    co_await m_ws.async_read(buffer);
    co_return buffer;
}

boost::asio::awaitable<void> WebSocketClient::close() {
    co_await m_ws.async_close(websocket::close_code::normal);
}

boost::asio::awaitable<WebSocketClient> WebSocketClient::create(const std::string_view host, const std::string_view port, net::io_context& ioc) {
    auto name = std::string(host);
    // The SSL context is required, and holds certificates
    ssl::context ctx{ssl::context::tlsv13_client};
    // Verify the remote server's certificate
    ctx.set_verify_mode(ssl::verify_none);

    // These objects perform our I/O
    tcp::resolver resolver(ioc);
    websocket::stream<ssl::stream<beast::tcp_stream>> ws(ioc, ctx);

    // Look up the domain name
    auto const results = co_await resolver.async_resolve(host, port);

    // Set a timeout on the operation
    beast::get_lowest_layer(ws).expires_after(std::chrono::seconds(30));

    // Make the connection on the IP address we get from a lookup
    auto ep = co_await beast::get_lowest_layer(ws).async_connect(results);

        // Set SNI Hostname (many hosts need this to handshake successfully)
    if(! SSL_set_tlsext_host_name(ws.next_layer().native_handle(), name.c_str())) {
        throw boost::system::system_error(static_cast<int>(::ERR_get_error()), net::error::get_ssl_category());
    }

    // Set the expected hostname in the peer certificate for verification
    ws.next_layer().set_verify_callback(ssl::host_name_verification(name));

    // Update the host string. This will provide the value of the
    // Host HTTP header during the WebSocket handshake.
    // See https://tools.ietf.org/html/rfc7230#section-5.4
    name += ':' + std::to_string(ep.port());

    // Perform the SSL handshake
    co_await ws.next_layer().async_handshake(ssl::stream_base::client);

    // Turn off the timeout on the tcp_stream, because
    // the websocket stream has its own timeout system.
    beast::get_lowest_layer(ws).expires_never();

    // Set suggested timeout settings for the websocket
    ws.set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));

    co_return WebSocketClient(std::move(ws), std::move(name));
}