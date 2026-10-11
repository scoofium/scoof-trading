#include "connect/ws/details/Session.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

#include <boost/asio/connect.hpp>
#include <boost/asio/post.hpp>

#include "connect/net/details/Endpoints.h"
#include "connect/ws/error/WSError.h"

namespace scoof::ws::detail {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace websocket = beast::websocket;
    namespace ssl = asio::ssl;

    namespace {
        // Maps the error that ended a connection to errc, or to nothing for a clean close.
        std::error_code classify(const boost::system::error_code ec, const WSStage stage, const websocket::close_code code) {
            if (!ec) {
                return {};
            }

            // Servers often drop TCP right after their close frame, without waiting for the
            // reply, and Beast then reports that error instead; the server ended the session
            // either way. A close frame without a code cannot be told apart from none.
            if (ec == websocket::error::closed || code != websocket::close_code::none) {
                const bool normal = code == websocket::close_code::normal || code == websocket::close_code::none;
                return normal ? std::error_code{} : errc::closed_by_server;
            }

            if (ec == beast::error::timeout || ec == asio::error::timed_out) {
                return errc::timeout;
            }

            if (ec == asio::error::operation_aborted) {
                return errc::aborted; // only finish() is ever given it, from close() while connecting
            }

            if (ec == websocket::error::upgrade_declined) {
                return errc::upgrade_declined;
            }

            switch (stage) {
                case WSStage::resolve: return errc::resolve_failed;
                case WSStage::connect: return errc::connect_failed;
                case WSStage::tls_handshake: return errc::tls_failed;
                case WSStage::ws_handshake: return errc::handshake_failed;
                case WSStage::open:
                case WSStage::closing: break;
            }

            // Once open, Beast's WebSocket errors are the server breaking the protocol; anything
            // else (EOF, reset, TLS errors) means the connection itself broke.
            const bool websocket_error = ec.category() == websocket::make_error_code(websocket::error::closed).category();
            return websocket_error ? errc::protocol_error : errc::connection_lost;
        }
    }

    Session::Session(io::detail::ContextImpl& context, WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options):
        _context(context),
        _io(context.io),
        _resolver(_io),
        _endpoint(std::move(endpoint)),
        _callbacks(std::move(callbacks)),
        _options(std::move(options)),
        _idle_timer(_io) {}

    void Session::connect(std::shared_ptr<ssl::context> tls) {
        // Closed, or the client abandoned, before the loop got to it.
        if (_started || _finished) {
            return;
        }

        _started = true;
        _tls = std::move(tls);
        _stream = std::make_unique<Stream>(_io, *_tls);
        _resolver.async_resolve(_endpoint.host, _endpoint.port, [self = shared_from_this()](const error_code ec, const tcp::resolver::results_type& results) {
            self->on_resolve(ec, results);
        });
    }

    void Session::on_resolve(const error_code ec, const tcp::resolver::results_type& results) {
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::connect;
        _endpoints = net::detail::interleave_families(results);
        _attempt = 0;
        _connect_deadline = Clock::now() + HANDSHAKE_TIMEOUT;
        if (_endpoints.empty()) {
            return finish(asio::error::not_found);
        }
        connect_next();
    }

    void Session::connect_next() {
        // Each address gets a share of the time left, so that one dropping packets does not take
        // it all; see interleave_families().
        auto& layer = beast::get_lowest_layer(*_stream);
        layer.expires_after(net::detail::attempt_timeout(_connect_deadline - Clock::now(), _endpoints.size() - _attempt));
        error_code ignored;
        layer.socket().close(ignored); // a failed attempt may leave it open, maybe for the other family
        layer.async_connect(_endpoints[_attempt], [self = shared_from_this()](const error_code ec) {
            self->on_connect(ec);
        });
    }

    void Session::on_connect(const error_code ec) {
        if (!_finished && ec && ++_attempt < _endpoints.size() && Clock::now() < _connect_deadline) {
            return connect_next();
        }
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::tls_handshake;
        beast::get_lowest_layer(*_stream).expires_after(
            net::detail::attempt_timeout(_connect_deadline - Clock::now(), _endpoints.size() - _attempt, net::detail::MAX_HANDSHAKE_WAIT));
        auto& tls_stream = _stream->next_layer();
        if (const auto prepare_ec = tls::prepare_client_stream(tls_stream, _endpoint.host)) {
            return finish(prepare_ec);
        }

        tls_stream.async_handshake(ssl::stream_base::client, [self = shared_from_this()](const error_code ec) {
            self->on_tls_handshake(ec);
        });
    }

    void Session::on_tls_handshake(const error_code ec) {
        // A handshake that timed out, as over a path that loses large packets, moves on to the
        // next address; one the server refused, such as for its certificate, would fail on any.
        if (!_finished && ec == beast::error::timeout && ++_attempt < _endpoints.size() && Clock::now() < _connect_deadline) {
            // On a stream of its own, as a TLS stream cannot be reused after a failed handshake;
            // from the loop, not from inside the old stream's handler.
            _stage = WSStage::connect;
            return asio::post(_io, [self = shared_from_this()] {
                if (self->_finished) {
                    return;
                }
                error_code ignored;
                beast::get_lowest_layer(*self->_stream).socket().close(ignored);
                self->_stream = std::make_unique<Stream>(self->_io, *self->_tls);
                self->connect_next();
            });
        }
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::ws_handshake;
        // From here the WebSocket stream times the handshake and the close itself; the idle
        // timeout, which the suggested client settings leave off, is watch_idle()'s job.
        beast::get_lowest_layer(*_stream).expires_never();
        _stream->set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));
        // Masking only guards against proxy cache poisoning, which TLS already rules out, so
        // the mask keys need not come from the slower cryptographic generator.
        _stream->secure_prng(false);
        // A message goes out as one frame, written in chunks of up to a TLS record, rather
        // than as one frame per 4 KiB.
        _stream->auto_fragment(false);
        _stream->write_buffer_bytes(WRITE_BUFFER_SIZE);
        // Pongs, and the server's own pings, show the connection is alive too. The stream keeps
        // the callback, and the session the stream, so it holds `this` rather than a reference
        // that would keep the session alive for ever; the stream only calls it while reading.
        _stream->control_callback([this](websocket::frame_type, beast::string_view) {
            _heard = true;
        });
        // Keeps the response, so that a declined upgrade can be reported with its status and body.
        _stream->async_handshake(_upgrade_response, _endpoint.host, _endpoint.target, [self = shared_from_this()](const error_code ec) {
            self->on_handshake(ec);
        });
    }

    void Session::on_handshake(const error_code &ec) {
        if (_finished || ec) {
            return finish(ec);
        }

        _open = true;
        _stage = WSStage::open;
        _stream->text(true);
        call_back(_callbacks.on_open, WSConnection(*this));

        read();
        write_next(); // frames sent before the handshake finished
        watch_idle();
    }

    void Session::read() {
        _stream->async_read(_inbox, [self = shared_from_this()](const error_code ec, std::size_t) {
            self->on_read(ec);
        });
    }

    void Session::on_read(const error_code ec) {
        // A read that completed before finish() closed the socket may still arrive after it:
        // nothing may be delivered after on_close.
        if (_finished) {
            return;
        }
        if (ec) {
            // During our own close the read is expected to fail; the close handler reports.
            if (!_closing) {
                finish(ec);
            }
            return;
        }

        _heard = true;
        const auto data = _inbox.cdata();
        call_back(_callbacks.on_message, WSConnection(*this), std::string_view(static_cast<const char*>(data.data()), data.size()));

        _inbox.clear();
        if (!_finished) {
            read();
        }
    }

    void Session::watch_idle() {
        _idle_timer.expires_after(_options.idle_timeout / IDLE_CHECKS);
        _idle_timer.async_wait([self = shared_from_this()](const error_code ec) {
            self->on_idle_check(ec);
        });
    }

    void Session::on_idle_check(const error_code ec) {
        // Once the close frame is out, the stream's own close timeout takes over.
        if (ec || _finished || _close_sent) {
            return;
        }

        if (_heard) {
            _heard = false;
            _silent_checks = 0;
        } else if (++_silent_checks == IDLE_CHECKS) {
            return finish(beast::error::timeout);
        } else if (_silent_checks == IDLE_CHECKS / 2 && !_ping_in_flight && !_closing) {
            _ping_in_flight = true;
            _stream->async_ping({}, [self = shared_from_this()](const error_code ping_ec) {
                self->on_ping(ping_ec);
            });
        }
        watch_idle();
    }

    void Session::on_ping(const error_code ec) {
        if (ec) {
            return finish(ec);
        }

        _ping_in_flight = false;
        if (_closing) {
            start_close_if_idle();
        }
    }

    void Session::send(const std::string_view text) {
        if (_staging.closed() || _finished) {
            return;
        }

        // Frames this thread staged before it started running the loop go first.
        if (_staging.drain_posted()) {
            drain();
        }

        _outbox.push(text);
        if (_open) {
            write_next();
        }
    }

    void Session::stage(const std::string_view text) {
        if (_staging.push(text)) {
            asio::post(_io, [self = shared_from_this()] { self->drain(); });
        }
    }

    void Session::drain() {
        if (_finished) {
            _staging.discard();
            return;
        }

        _staging.drain_into(_outbox);
        if (_open) {
            write_next();
        }
    }

    void Session::request_close() {
        _staging.close();
    }

    void Session::write_next() {
        if (_write_in_flight || _finished) {
            return;
        }

        const auto frame = _outbox.front();
        if (!frame) {
            if (_closing) {
                start_close_if_idle();
            }
            return;
        }

        _write_in_flight = true;
        _stream->async_write(asio::buffer(*frame), [self = shared_from_this()](const error_code ec, std::size_t) {
            self->on_write(ec);
        });
    }

    void Session::on_write(const error_code ec) {
        // finish() emptied the outbox, so a write that completed just before it has nothing to pop.
        if (_finished) {
            return;
        }
        if (ec) {
            return finish(ec);
        }

        _write_in_flight = false;
        _outbox.pop();
        write_next();
    }

    void Session::close() {
        if (_closing || _finished) {
            return;
        }

        _closing = true;
        if (!_started) {
            return finish({});
        }

        if (!_open) {
            // Still connecting: abort, rather than finishing a handshake nobody wants.
            return finish(asio::error::operation_aborted);
        }

        _stage = WSStage::closing;
        start_close_if_idle();
    }

    void Session::start_close_if_idle() {
        // Beast allows only one of ping and close at a time.
        if (_close_sent || _write_in_flight || _ping_in_flight || _outbox.has_pending() || _finished) {
            return;
        }

        _close_sent = true;
        _stream->async_close(websocket::close_code::normal, [self = shared_from_this()](const error_code ec) {
            // Many servers drop TCP right after the close frame without a TLS close_notify;
            // the WebSocket session has ended cleanly by then, so that is not an error.
            self->finish(ec == ssl::error::stream_truncated ? error_code{} : ec);
        });
    }

    void Session::finish(const error_code ec) {
        if (_finished) {
            return;
        }

        finish_with(describe_close(ec));
    }

    void Session::finish_with(const WSCloseInfo& info) {
        if (_finished) {
            return;
        }

        _finished = true;

        // Cancels whatever is still in flight; those handlers then see `_finished`.
        error_code ignored;
        _resolver.cancel();
        _idle_timer.cancel();
        if (_stream) {
            beast::get_lowest_layer(*_stream).socket().close(ignored);
        }
        _outbox.clear();
        _write_in_flight = false;
        _ping_in_flight = false;

        call_back(_callbacks.on_close, info);
    }

    void Session::abandon() {
        _abandoned = true;
        _staging.close();
        if (!_calling_back) {
            _callbacks = {}; // lets go of what they hold now; else once the running one returns
        }
        finish(asio::error::operation_aborted);
    }

    template<typename Callback, typename... Args>
    void Session::call_back(const Callback& callback, Args&&... args) {
        if (!callback || _abandoned) {
            return;
        }
        _calling_back = true;
        callback(std::forward<Args>(args)...);
        _calling_back = false;
        if (_abandoned) {
            _callbacks = {};
        }
    }

    WSCloseInfo Session::describe_close(const error_code ec) const {
        // Stays empty unless the server sent a close frame.
        const auto reason = _stream ? _stream->reason() : websocket::close_reason{};
        WSCloseInfo info{
            .error = classify(ec, _stage, static_cast<websocket::close_code>(reason.code)),
            .cause = ec,
            .stage = _stage,
            .close_code = static_cast<std::uint16_t>(reason.code),
            .close_reason = std::string(reason.reason.data(), reason.reason.size()),
        };

        if (ec == websocket::error::upgrade_declined) {
            info.http_status = _upgrade_response.result_int();
            info.http_body = _upgrade_response.body();
        }
        return info;
    }
}
