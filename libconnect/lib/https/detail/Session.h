#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <string>

#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include "https/HttpsClient.h"

namespace scoof::https::detail {
    class Session final {
    public:
        Session(HttpsEndpoint endpoint, HttpsOptions options, boost::asio::ssl::context tls);

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        [[nodiscard]]
        boost::asio::io_context& io() noexcept {
            return _io;
        }

        // request() and close() from the event loop thread.
        void request(HttpsRequest request, HttpsHandler handler);
        void close();

    private:
        using error_code = boost::system::error_code;
        using tcp = boost::asio::ip::tcp;
        using Stream = boost::beast::ssl_stream<boost::beast::tcp_stream>;

        struct Pending final {
            HttpsRequest request;
            HttpsHandler handler;
            bool retried{false};
        };

        // Starts the request at the front of the queue, unless one is in flight already.
        void next();

        void connect();
        void on_resolve(error_code ec, const tcp::resolver::results_type& results);
        void on_connect(error_code ec);
        void on_tls_handshake(error_code ec);

        void write();
        void on_write(error_code ec);
        void on_read(error_code ec);

        // The request in flight failed with `ec`: retries it on a new connection if it may be,
        // else reports the failure.
        void fail(error_code ec);

        // Removes the request in flight and calls its handler with `result`, then starts the next.
        void complete(HttpsResult result);

        // Closes the connection; the next request opens a new one. The stream itself is kept
        // until then, since operations still pending on it refer to it.
        void drop_connection();

        // Builds the HTTP message for `request`.
        void build(const HttpsRequest& request);

        boost::asio::io_context _io;
        // Keeps run() going between requests, until close().
        std::optional<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> _work;
        tcp::resolver _resolver;
        boost::asio::ssl::context _tls;
        std::unique_ptr<Stream> _stream;

        HttpsEndpoint _endpoint;
        HttpsOptions _options;
        std::string _host_header;

        std::deque<Pending> _queue;
        boost::beast::flat_buffer _buffer;
        boost::beast::http::request<boost::beast::http::string_body> _message;
        std::optional<boost::beast::http::response_parser<boost::beast::http::string_body>> _parser;

        HttpsStage _stage{HttpsStage::queued};
        bool _in_flight{false};
        bool _connected{false};
        bool _reused{false}; // the connection has carried a whole exchange before the current one
        bool _closed{false};
    };
}
