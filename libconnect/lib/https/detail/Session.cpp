#include "Session.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

#include <boost/asio/connect.hpp>
#include <boost/asio/post.hpp>

#include "https/HttpsError.h"
#include "tls/TlsContext.h"

namespace scoof::https::detail {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace http = beast::http;
    namespace ssl = asio::ssl;

    namespace {
        http::verb to_verb(const HttpMethod method) noexcept {
            switch (method) {
                case HttpMethod::get:     return http::verb::get;
                case HttpMethod::head:    return http::verb::head;
                case HttpMethod::post:    return http::verb::post;
                case HttpMethod::put:     return http::verb::put;
                case HttpMethod::patch:   return http::verb::patch;
                case HttpMethod::delete_: return http::verb::delete_;
            }
            std::unreachable();
        }

        bool equals_ignoring_case(const std::string_view a, const std::string_view b) {
            return std::ranges::equal(a, b, [](const unsigned char x, const unsigned char y) {
                return std::tolower(x) == std::tolower(y);
            });
        }

        // Maps the error that failed a request to errc.
        std::error_code classify(const boost::system::error_code ec, const HttpsStage stage) {
            if (ec == beast::error::timeout || ec == asio::error::timed_out) {
                return errc::timeout;
            }

            if (ec == asio::error::operation_aborted) {
                return errc::aborted;
            }

            if (ec == http::error::body_limit) {
                return errc::response_too_large;
            }

            switch (stage) {
                case HttpsStage::queued: return errc::aborted;
                case HttpsStage::resolve: return errc::resolve_failed;
                case HttpsStage::connect: return errc::connect_failed;
                case HttpsStage::tls_handshake: return errc::tls_failed;
                case HttpsStage::write:
                case HttpsStage::read: break;
            }

            // A response cut short is the connection breaking; any other HTTP parse error is
            // the server breaking the protocol. Anything else (reset, TLS errors) broke the connection.
            if (ec == http::error::end_of_stream || ec == http::error::partial_message) {
                return errc::connection_lost;
            }
            const bool http_error = ec.category() == make_error_code(http::error::end_of_stream).category();
            return http_error ? errc::protocol_error : errc::connection_lost;
        }
    }

    Session::Session(HttpsEndpoint endpoint, HttpsOptions options, ssl::context tls):
        _work(asio::make_work_guard(_io)),
        _resolver(_io),
        _tls(std::move(tls)),
        _endpoint(std::move(endpoint)),
        _options(std::move(options)),
        _host_header(_endpoint.port == "443" ? _endpoint.host : _endpoint.host + ":" + _endpoint.port) {}

    void Session::request(HttpsRequest request, HttpsHandler handler) {
        if (_closed) {
            // Posted rather than called, so that a handler never runs inside request().
            asio::post(_io, [handler = std::move(handler)]() mutable {
                handler(std::unexpected(HttpsFailure{.error = errc::aborted, .stage = HttpsStage::queued}));
            });
            return;
        }

        _queue.push_back({.request = std::move(request), .handler = std::move(handler)});
        next();
    }

    void Session::next() {
        if (_in_flight || _closed || _queue.empty()) {
            return;
        }

        _in_flight = true;
        if (_connected) {
            write();
        } else {
            connect();
        }
    }

    void Session::connect() {
        _stage = HttpsStage::resolve;
        _reused = false;
        _buffer.clear();
        _stream = std::make_unique<Stream>(_io, _tls);
        _resolver.async_resolve(_endpoint.host, _endpoint.port, [this](const error_code ec, const tcp::resolver::results_type& results) {
            on_resolve(ec, results);
        });
    }

    void Session::on_resolve(const error_code ec, const tcp::resolver::results_type& results) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _stage = HttpsStage::connect;
        beast::get_lowest_layer(*_stream).expires_after(_options.connect_timeout);
        beast::get_lowest_layer(*_stream).async_connect(results, [this](const error_code ec, const tcp::endpoint&) {
            on_connect(ec);
        });
    }

    void Session::on_connect(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _stage = HttpsStage::tls_handshake;
        if (const auto prepare_ec = tls::prepare_client_stream(*_stream, _endpoint.host)) {
            return fail(prepare_ec);
        }
        _stream->async_handshake(ssl::stream_base::client, [this](const error_code ec) {
            on_tls_handshake(ec);
        });
    }

    void Session::on_tls_handshake(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _connected = true;
        write();
    }

    void Session::build(const HttpsRequest& request) {
        _message = {};
        _message.method(to_verb(request.method));
        _message.target(request.target);
        _message.version(11);

        const auto has = [&request](const std::string_view name) {
            return std::ranges::any_of(request.headers, [name](const HttpsHeader& h) { return equals_ignoring_case(h.name, name); });
        };
        if (!has("Host")) {
            _message.set(http::field::host, _host_header);
        }
        if (!has("User-Agent") && !_options.user_agent.empty()) {
            _message.set(http::field::user_agent, _options.user_agent);
        }
        for (const auto& [name, value]: request.headers) {
            _message.insert(name, value);
        }

        // Copied, not moved: the request is kept for a retry.
        _message.body() = request.body;
        _message.prepare_payload();
    }

    void Session::write() {
        _stage = HttpsStage::write;
        const auto& request = _queue.front().request;
        build(request);

        _parser.emplace();
        _parser->body_limit(_options.max_response_size);
        _parser->skip(request.method == HttpMethod::head); // no body follows, whatever the headers say

        beast::get_lowest_layer(*_stream).expires_after(_options.request_timeout);
        http::async_write(*_stream, _message, [this](const error_code ec, std::size_t) {
            on_write(ec);
        });
    }

    void Session::on_write(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _stage = HttpsStage::read;
        http::async_read(*_stream, _buffer, *_parser, [this](const error_code ec, std::size_t) {
            on_read(ec);
        });
    }

    void Session::on_read(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        auto& message = _parser->get();
        HttpsResponse response{.status = message.result_int()};
        for (const auto& field: message) {
            response.headers.push_back({std::string(field.name_string()), std::string(field.value())});
        }
        response.body = std::move(message.body());
        const bool keep_alive = message.keep_alive();
        _parser.reset();

        beast::get_lowest_layer(*_stream).expires_never();
        if (keep_alive) {
            _reused = true;
        } else {
            drop_connection();
        }
        complete(std::move(response));
    }

    void Session::fail(const error_code ec) {
        auto& pending = _queue.front();
        // An idle kept-alive connection the server closed shows up as an error here, before
        // any of the response; only then may the request not have reached the server at all.
        const bool stale_connection = _reused && (_stage == HttpsStage::write || _stage == HttpsStage::read)
            && !(_parser && _parser->got_some()) && ec != beast::error::timeout;
        drop_connection();

        if (stale_connection && !pending.retried && is_idempotent(pending.request.method)) {
            pending.retried = true;
            _in_flight = false;
            return next();
        }

        complete(std::unexpected(HttpsFailure{.error = classify(ec, _stage), .cause = ec, .stage = _stage}));
    }

    void Session::complete(HttpsResult result) {
        auto handler = std::move(_queue.front().handler);
        _queue.pop_front();
        _in_flight = false;
        _stage = HttpsStage::queued;

        handler(std::move(result));
        next();
    }

    void Session::drop_connection() {
        _connected = false;
        _parser.reset();
        if (_stream) {
            error_code ignored;
            beast::get_lowest_layer(*_stream).socket().close(ignored);
        }
    }

    void Session::close() {
        if (_closed) {
            return;
        }

        _closed = true;
        // Cancels whatever is in flight; those handlers then see `_closed`.
        _resolver.cancel();
        drop_connection();

        const auto in_flight_stage = _stage;
        auto queue = std::move(_queue);
        _queue.clear(); // moved-from state is unspecified
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const auto stage = i == 0 && _in_flight ? in_flight_stage : HttpsStage::queued;
            queue[i].handler(std::unexpected(HttpsFailure{.error = errc::aborted, .stage = stage}));
        }
        _in_flight = false;
        _work.reset();
    }
}
