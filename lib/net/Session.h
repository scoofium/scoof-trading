#pragma once
#include <string>

#include <boost/asio/ssl/context.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

namespace core {
    class Session final {
        using executor_with_default = boost::asio::use_awaitable_t<>::executor_with_default<boost::asio::any_io_executor>;
        using tcp_stream = boost::beast::tcp_stream::rebind_executor<executor_with_default>::other;
        using ssl_stream = boost::beast::ssl_stream<boost::beast::tcp_stream>;

        using dynamic_response = boost::beast::http::response<boost::beast::http::string_body>;

        explicit Session(std::string&& host, ssl_stream&& stream, boost::asio::ssl::context&& ctx) noexcept:
            m_host(host),
            m_stream(std::move(stream)),
            m_ctx(std::move(ctx)) {}

    public:
        boost::asio::awaitable<dynamic_response> request();
        boost::asio::awaitable<void> get(const std::string& request);

        static boost::asio::awaitable<Session> create(std::string&& host, const std::string& port);

    private:
        std::string m_host;
        boost::asio::ssl::context m_ctx;
        ssl_stream m_stream;
    };
}
