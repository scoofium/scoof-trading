#include "connect/https/details/Session.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>
#include <variant>
#include <vector>

#include <boost/asio/post.hpp>

#include "connect/https/HttpsConnection.h"
#include "connect/https/error/HttpsError.h"
#include "connect/net/details/Endpoints.h"
#include "connect/tls/TlsContext.h"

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

    Session::Session(io::detail::ContextImpl& context, HttpsEndpoint endpoint, HttpsOptions options, std::shared_ptr<ssl::context> tls):
        _context(context),
        _io(context.io),
        _resolver(_io),
        _tls(std::move(tls)),
        _endpoint(std::move(endpoint)),
        _options(std::move(options)),
        _host_header(_endpoint.port == (_options.tls ? "443" : "80") ? _endpoint.host : _endpoint.host + ":" + _endpoint.port) {}

    std::unique_ptr<Session::Stream> Session::make_stream() const {
        if (_options.tls) {
            return std::make_unique<Stream>(std::in_place_type<TlsStream>, _io, *_tls);
        }
        return std::make_unique<Stream>(std::in_place_type<PlainStream>, _io);
    }

    beast::tcp_stream& Session::tcp_layer() const {
        return std::visit([](auto& stream) -> beast::tcp_stream& { return beast::get_lowest_layer(stream); }, *_stream);
    }

    Session::Message Session::to_message(HttpsRequest request) const {
        Message message(to_verb(request.method), request.target, 11);
        message.set(http::field::host, _host_header);
        if (!_options.user_agent.empty()) {
            message.set(http::field::user_agent, _options.user_agent);
        }
        for (auto& [name, value]: request.headers) {
            // Host and User-Agent replace the defaults; any other header may repeat.
            if (beast::iequals(name, "Host") || beast::iequals(name, "User-Agent")) {
                message.set(name, std::move(value));
            } else {
                message.insert(name, std::move(value));
            }
        }
        message.body() = std::move(request.body);
        message.prepare_payload();
        return message;
    }

    void Session::request(HttpsRequest request, HttpsHandler handler) {
        if (_closed) {
            // Posted rather than called, so that a handler never runs inside request().
            asio::post(_io, [self = shared_from_this(), handler = std::move(handler)]() mutable {
                if (!self->_abandoned) {
                    self->call_back(handler, std::unexpected(HttpsFailure{.error = errc::aborted, .stage = HttpsStage::queued}));
                }
            });
            return;
        }

        const auto method = request.method;
        _queue.push_back({.message = to_message(std::move(request)), .handler = std::move(handler), .method = method});
        next();
    }

    void Session::next() {
        if (_in_flight || _closed || _queue.empty()) {
            return;
        }

        _in_flight = true;
        // A server closes an idle kept-alive connection when it likes, without being asked. One
        // it has closed already is opened again before the request is written, so that no
        // request goes out on it: a POST could not be retried, since it might have been acted on.
        if (_connected && closed_by_server()) {
            drop_connection();
        }
        if (_connected) {
            write();
        } else {
            connect();
        }
    }

    bool Session::closed_by_server() {
        if (_buffer.size() != 0) {
            return true; // bytes after the last response, which nothing asked for
        }
        auto& socket = tcp_layer().socket();
        error_code ec;
        const bool was_non_blocking = socket.non_blocking();
        // Each reports what failed in its error_code, which is looked at.
        static_cast<void>(socket.non_blocking(true, ec));
        if (ec) {
            return true; // a socket that cannot be asked is no use for a request
        }
        std::array<char, 1> byte{};
        // The byte, if there is one, stays unread: the connection is dropped either way.
        static_cast<void>(socket.receive(asio::buffer(byte), tcp::socket::message_peek, ec));
        error_code restore_ec;
        static_cast<void>(socket.non_blocking(was_non_blocking, restore_ec));
        // Nothing to read yet is a connection still open; the end of the stream, an error, or
        // a byte is one closing or closed.
        const bool open = ec == asio::error::would_block || ec == asio::error::try_again;
        return !open || restore_ec;
    }

    void Session::connect() {
        _reused = false;
        _buffer.clear();
        _stream = make_stream();
        if (_resolved && Clock::now() - _resolved_at < RESOLVE_CACHE_LIFETIME) {
            _connecting_to_cached = true;
            connect_to(*_resolved);
        } else {
            resolve();
        }
    }

    void Session::resolve() {
        _stage = HttpsStage::resolve;
        _connecting_to_cached = false;
        _resolver.async_resolve(_endpoint.host, _endpoint.port, [self = shared_from_this()](const error_code ec, const tcp::resolver::results_type& results) {
            self->on_resolve(ec, results);
        });
    }

    void Session::on_resolve(const error_code ec, const tcp::resolver::results_type& results) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _resolved = results;
        _resolved_at = Clock::now();
        connect_to(results);
    }

    void Session::connect_to(const tcp::resolver::results_type& endpoints) {
        _stage = HttpsStage::connect;
        _endpoints = net::detail::interleave_families(endpoints);
        _attempt = 0;
        _connect_deadline = Clock::now() + _options.connect_timeout;
        if (_endpoints.empty()) {
            return on_connect(asio::error::not_found);
        }
        connect_next();
    }

    void Session::connect_next() {
        auto& layer = tcp_layer();
        layer.expires_after(net::detail::attempt_timeout(_connect_deadline - Clock::now(), _endpoints.size() - _attempt));
        error_code ignored;
        layer.socket().close(ignored); // a failed attempt may leave it open, maybe for the other family
        layer.async_connect(_endpoints[_attempt], [self = shared_from_this()](const error_code ec) {
            self->on_connect(ec);
        });
    }

    void Session::on_connect(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec && ++_attempt < _endpoints.size() && Clock::now() < _connect_deadline) {
            return connect_next();
        }
        if (ec && _connecting_to_cached) {
            // The addresses may have changed since they were resolved: look them up again.
            _resolved.reset();
            return resolve();
        }
        if (ec) {
            return fail(ec);
        }

        auto* tls_stream = std::get_if<TlsStream>(_stream.get());
        if (tls_stream == nullptr) {
            _connected = true;
            return write();
        }

        _stage = HttpsStage::tls_handshake;
        tcp_layer().expires_after(
            net::detail::attempt_timeout(_connect_deadline - Clock::now(), _endpoints.size() - _attempt, net::detail::MAX_HANDSHAKE_WAIT));
        if (const auto prepare_ec = tls::prepare_client_stream(*tls_stream, _endpoint.host)) {
            return fail(prepare_ec);
        }
        tls_stream->async_handshake(ssl::stream_base::client, [self = shared_from_this()](const error_code ec) {
            self->on_tls_handshake(ec);
        });
    }

    void Session::on_tls_handshake(const error_code ec) {
        if (_closed) {
            return;
        }
        // A handshake that timed out, as over a path that loses large packets, moves on to the
        // next address; one the server refused, such as for its certificate, would fail on any.
        if (ec == beast::error::timeout && ++_attempt < _endpoints.size() && Clock::now() < _connect_deadline) {
            // On a stream of its own, as a TLS stream cannot be reused after a failed handshake;
            // from the loop, not from inside the old stream's handler.
            _stage = HttpsStage::connect;
            return asio::post(_io, [self = shared_from_this()] {
                if (self->_closed) {
                    return;
                }
                error_code ignored;
                self->tcp_layer().socket().close(ignored);
                self->_stream = self->make_stream();
                self->connect_next();
            });
        }
        if (ec) {
            return fail(ec);
        }

        _connected = true;
        write();
    }

    void Session::write() {
        _stage = HttpsStage::write;
        const auto& message = _queue.front().message;

        _parser.emplace();
        _parser->body_limit(_options.max_response_size);
        _parser->skip(message.method() == http::verb::head); // no body follows, whatever the headers say

        tcp_layer().expires_after(_options.request_timeout);
        std::visit([&](auto& stream) {
            http::async_write(stream, message, [self = shared_from_this()](const error_code ec, std::size_t) {
                self->on_write(ec);
            });
        }, *_stream);
    }

    void Session::on_write(const error_code ec) {
        if (_closed) {
            return;
        }
        if (ec) {
            return fail(ec);
        }

        _stage = HttpsStage::read;
        std::visit([&](auto& stream) {
            http::async_read(stream, _buffer, *_parser, [self = shared_from_this()](const error_code ec, std::size_t) {
                self->on_read(ec);
            });
        }, *_stream);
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
        response.headers.reserve(static_cast<std::size_t>(std::distance(message.begin(), message.end())));
        for (const auto& field: message) {
            response.headers.push_back({std::string(field.name_string()), std::string(field.value())});
        }
        response.body = std::move(message.body());
        const bool keep_alive = message.keep_alive();
        _parser.reset();

        tcp_layer().expires_never();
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

        if (stale_connection && !pending.retried && is_idempotent(pending.method)) {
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

        call_back(handler, std::move(result));
        next();
    }

    void Session::drop_connection() {
        _connected = false;
        _parser.reset();
        if (_stream) {
            error_code ignored;
            tcp_layer().socket().close(ignored);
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

        std::vector<std::pair<HttpsHandler, HttpsStage>> handlers;
        handlers.reserve(_queue.size());
        for (std::size_t i = 0; i < _queue.size(); ++i) {
            handlers.emplace_back(std::move(_queue[i].handler), i == 0 && _in_flight ? _stage : HttpsStage::queued);
        }
        // The cancelled write of the request in flight may still refer to its message, until
        // its handler has run: that one stays, for as long as the session does.
        _queue.erase(_in_flight && !_queue.empty() ? std::next(_queue.begin()) : _queue.begin(), _queue.end());
        _in_flight = false;

        if (_abandoned) {
            return;
        }
        for (auto& [handler, stage]: handlers) {
            call_back(handler, std::unexpected(HttpsFailure{.error = errc::aborted, .stage = stage}));
        }
    }

    void Session::call_back(HttpsHandler& handler, HttpsResult result) {
        ++_calling_back;
        handler(std::move(result), HttpsConnection(*this));
        --_calling_back;
    }

    void Session::abandon() {
        _abandoned = true;
        close();
    }
}
