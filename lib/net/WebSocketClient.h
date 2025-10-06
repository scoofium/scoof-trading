#pragma once

#include <string>
#include <boost/asio/awaitable.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/websocket/stream.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

class WebSocketClient final {
public:
    using websocket_t = boost::beast::websocket::stream<boost::asio::ssl::stream<boost::beast::tcp_stream>>;
    using str_request = boost::beast::http::request<boost::beast::http::string_body>;
    using str_response = boost::beast::http::response<boost::beast::http::string_body>;

private:
    explicit WebSocketClient(websocket_t&& ws, std::string&& host) noexcept:
        m_ws(std::move(ws)),
        m_host(std::move(host)) {}

public:
    [[nodiscard]]
    boost::asio::awaitable<boost::beast::flat_buffer> send(const std::string &url, const std::string& request);

    [[nodiscard]]
    boost::asio::awaitable<boost::beast::flat_buffer> read();

    [[nodiscard]]
    boost::asio::awaitable<void> close();

    [[nodiscard]]
    static boost::asio::awaitable<WebSocketClient> create(std::string&& host, const std::string& port, boost::asio::io_context& ioc);

private:
    websocket_t m_ws;
    std::string m_host;
};