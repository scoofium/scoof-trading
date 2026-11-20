#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include "connect/https/HttpsEndpoint.h"
#include "connect/https/HttpsHandler.h"
#include "connect/https/HttpsOptions.h"
#include "connect/https/error/HttpsStage.h"
#include "connect/https/message/HttpMethod.h"
#include "connect/https/message/HttpsRequest.h"
#include "connect/https/message/HttpsResult.h"
#include "connect/io/details/ContextImpl.h"

namespace scoof::https::detail {
    // The connection and the queue of requests. Its handlers each hold a reference to it, so
    // that it stays alive until the last of them has run, even once the HttpsClient is gone.
    class Session final: public std::enable_shared_from_this<Session> {
    public:
        Session(io::detail::ContextImpl& context, HttpsEndpoint endpoint, HttpsOptions options, std::shared_ptr<boost::asio::ssl::context> tls);

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        [[nodiscard]]
        boost::asio::io_context& io() noexcept {
            return _io;
        }

        [[nodiscard]]
        io::detail::ContextImpl& context() noexcept {
            return _context;
        }

        // request() and close() from the event loop thread.
        void request(HttpsRequest request, HttpsHandler handler);
        void close();

        // Fails everything without calling back: the HttpsClient is being destroyed.
        void abandon();

        // Whether a handler is running: the only time an HttpsConnection may be used.
        [[nodiscard]]
        bool calling_back() const noexcept {
            return _calling_back > 0;
        }

    private:
        using error_code = boost::system::error_code;
        using tcp = boost::asio::ip::tcp;
        // TLS over TCP, or plain TCP when HttpsOptions::tls is off.
        using TlsStream = boost::beast::ssl_stream<boost::beast::tcp_stream>;
        using PlainStream = boost::beast::tcp_stream;
        using Stream = std::variant<TlsStream, PlainStream>;
        using Message = boost::beast::http::request<boost::beast::http::string_body>;
        using Clock = std::chrono::steady_clock;

        // A request, already in the form it is written in: a retry writes the same message again.
        struct Pending final {
            Message message;
            HttpsHandler handler;
            HttpMethod method;
            bool retried{false};
        };

        // Resolved addresses are reused for this long, so that reconnecting skips the lookup.
        static constexpr auto RESOLVE_CACHE_LIFETIME = std::chrono::minutes(1);

        [[nodiscard]]
        Message to_message(HttpsRequest request) const;

        // A new stream, of TLS or not as the options say.
        [[nodiscard]]
        std::unique_ptr<Stream> make_stream() const;

        // The TCP stream under the TLS one, if there is one: its socket and its timeouts.
        [[nodiscard]]
        boost::beast::tcp_stream& tcp_layer() const;

        // Starts the request at the front of the queue, unless one is in flight already.
        void next();

        void connect();
        void resolve();
        void on_resolve(error_code ec, const tcp::resolver::results_type& results);
        void connect_to(const tcp::resolver::results_type& endpoints);
        // Tries the address at `_attempt` with its share of the time left to connect, so that an
        // address that never answers, such as IPv6 without a route, leaves time for the others.
        void connect_next();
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

        void call_back(HttpsHandler& handler, HttpsResult result);

        // Whether the server has closed the kept-alive connection, or begun to: it has sent the
        // end of the stream, reset it, or sent anything at all while no request was out, which
        // can only be a TLS close_notify or bytes no request asked for. Looked at without
        // blocking, by peeking at the socket.
        [[nodiscard]]
        bool closed_by_server();

        // Closes the connection; the next request opens a new one. The stream itself is kept
        // until then, since operations still pending on it refer to it.
        void drop_connection();

        io::detail::ContextImpl& _context;
        boost::asio::io_context& _io;
        tcp::resolver _resolver;
        // Shared with the context's other clients of the same CA settings; null without TLS.
        std::shared_ptr<boost::asio::ssl::context> _tls;
        std::unique_ptr<Stream> _stream;

        HttpsEndpoint _endpoint;
        HttpsOptions _options;
        std::string _host_header;

        std::optional<tcp::resolver::results_type> _resolved;
        Clock::time_point _resolved_at;
        bool _connecting_to_cached{false};
        std::vector<tcp::endpoint> _endpoints; // being connected to, the address families alternating
        std::size_t _attempt{0};
        Clock::time_point _connect_deadline; // for connecting and the TLS handshake together

        // Front first; elements keep their address while others are added, so the message in
        // flight stays put.
        std::deque<Pending> _queue;
        boost::beast::flat_buffer _buffer;
        std::optional<boost::beast::http::response_parser<boost::beast::http::string_body>> _parser;

        HttpsStage _stage{HttpsStage::queued};
        bool _in_flight{false};
        bool _connected{false};
        bool _reused{false}; // the connection has carried a whole exchange before the current one
        bool _closed{false};
        bool _abandoned{false}; // closed by the client's destructor: no handler is called
        int _calling_back{0};   // handlers running; close() from one calls others
    };
}
