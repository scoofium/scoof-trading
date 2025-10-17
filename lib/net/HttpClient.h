#pragma once
#include <string>

#include <boost/asio/ssl/context.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

namespace core {
    class HttpClient final {
    public:
        using executor_with_default = boost::asio::use_awaitable_t<>::executor_with_default<boost::asio::any_io_executor>;
        using tcp_stream = boost::beast::tcp_stream::rebind_executor<executor_with_default>::other;
        using ssl_stream = boost::beast::ssl_stream<boost::beast::tcp_stream>;
        using str_request = boost::beast::http::request<boost::beast::http::string_body>;
        using str_response = boost::beast::http::response<boost::beast::http::string_body>;

    private:
        explicit HttpClient(std::string&& host, std::string port, boost::asio::ssl::context&& ctx) noexcept:
            m_host(std::move(host)),
            m_port(std::move(port)),
            m_ctx(std::move(ctx)) {}

    public:
        /** *
         * Open connection to the server
         */
        boost::asio::awaitable<void> open_connection();

        /**
         * Close connection to the server
         */
        boost::asio::awaitable<void> close_connection();

        /**
         * Send GET request
         */
        [[nodiscard]]
        boost::asio::awaitable<str_response> get(const std::string& request);

        [[nodiscard]]
        boost::asio::awaitable<str_response> get(str_request&& http_req);

        /** *
         * Send POST request
         */
        [[nodiscard]]
        boost::asio::awaitable<str_response> post(str_request&& http_req);

        [[nodiscard]]
        static boost::asio::awaitable<HttpClient> create(std::string_view host, std::string_view port);

    private:
        [[nodiscard]]
        boost::asio::awaitable<str_response> request();

        ssl_stream& stream();

        std::string m_host;
        std::string m_port;
        boost::asio::ssl::context m_ctx;
        std::optional<ssl_stream> m_stream;
        boost::beast::flat_buffer m_flat_buffer;
    };
}