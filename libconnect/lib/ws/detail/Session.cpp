#include "Session.h"

#include <cstdint>
#include <string>
#include <utility>

#include <boost/asio/connect.hpp>
#include <boost/asio/post.hpp>

#include <openssl/ssl.h>

#include "TlsContext.h"
#include "ws/WSError.h"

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
                case WSStage::setup: return errc::tls_setup_failed; // reported by connect(), not here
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

    Session::Session(WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options):
        _resolver(_io),
        _endpoint(std::move(endpoint)),
        _callbacks(std::move(callbacks)),
        _options(std::move(options)) {}

    void Session::connect(std::expected<ssl::context, TlsSetupError> tls) {
        if (_started) {
            return;
        }

        _started = true;
        if (!tls) {
            _stage = WSStage::setup;
            return finish_with({.error = tls.error().error, .cause = tls.error().cause, .stage = WSStage::setup});
        }

        _tls = std::make_unique<ssl::context>(std::move(*tls));
        _stream = std::make_unique<Stream>(_io, *_tls);
        _resolver.async_resolve(_endpoint.host, _endpoint.port, [this](const error_code ec, const tcp::resolver::results_type& results) {
            on_resolve(ec, results);
        });
    }

    void Session::on_resolve(const error_code ec, const tcp::resolver::results_type& results) {
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::connect;
        beast::get_lowest_layer(*_stream).expires_after(HANDSHAKE_TIMEOUT);
        beast::get_lowest_layer(*_stream).async_connect(results, [this](const error_code ec, const tcp::endpoint&) {
            on_connect(ec);
        });
    }

    void Session::on_connect(const error_code ec) {
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::tls_handshake;
        auto& tls_stream = _stream->next_layer();
        // SNI, required by most hosts behind a CDN.
        if (!SSL_set_tlsext_host_name(tls_stream.native_handle(), _endpoint.host.c_str())) {
            return finish(error_code(static_cast<int>(ERR_get_error()), asio::error::get_ssl_category()));
        }

        tls_stream.set_verify_callback(ssl::host_name_verification(_endpoint.host));
        tls_stream.async_handshake(ssl::stream_base::client, [this](const error_code ec) {
            on_tls_handshake(ec);
        });
    }

    void Session::on_tls_handshake(const error_code ec) {
        if (_finished || ec) {
            return finish(ec);
        }

        _stage = WSStage::ws_handshake;
        // From here the WebSocket stream keeps its own timeouts. The suggested client settings
        // have no idle timeout and no pings, so a silently dropped connection would never be
        // noticed: ping after half the idle timeout, and fail if nothing arrives in all of it.
        beast::get_lowest_layer(*_stream).expires_never();
        auto timeout = websocket::stream_base::timeout::suggested(beast::role_type::client);
        timeout.idle_timeout = _options.idle_timeout;
        timeout.keep_alive_pings = true;
        _stream->set_option(timeout);
        // Keeps the response, so that a declined upgrade can be reported with its status and body.
        _stream->async_handshake(_upgrade_response, _endpoint.host, _endpoint.target, [this](const error_code ec) {
            on_handshake(ec);
        });
    }

    void Session::on_handshake(const error_code &ec) {
        if (_finished || ec) {
            return finish(ec);
        }

        _open = true;
        _stage = WSStage::open;
        _stream->text(true);
        if (_callbacks.on_open) {
            _callbacks.on_open();
        }

        read();
        write_next(); // frames sent before the handshake finished
    }

    void Session::read() {
        _stream->async_read(_inbox, [this](const error_code ec, std::size_t) {
            on_read(ec);
        });
    }

    void Session::on_read(const error_code ec) {
        if (ec) {
            // During our own close the read is expected to fail; the close handler reports.
            if (!_closing) {
                finish(ec);
            }
            return;
        }

        if (_callbacks.on_message) {
            const auto data = _inbox.cdata();
            _callbacks.on_message(std::string_view(static_cast<const char*>(data.data()), data.size()));
        }

        _inbox.clear();
        if (!_finished) {
            read();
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
            asio::post(_io, [this] { drain(); });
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
        _stream->async_write(asio::buffer(*frame), [this](const error_code ec, std::size_t) {
            on_write(ec);
        });
    }

    void Session::on_write(const error_code ec) {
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
        if (_close_sent || _write_in_flight || _outbox.has_pending() || _finished) {
            return;
        }

        _close_sent = true;
        _stream->async_close(websocket::close_code::normal, [this](const error_code ec) {
            // Many servers drop TCP right after the close frame without a TLS close_notify;
            // the WebSocket session has ended cleanly by then, so that is not an error.
            finish(ec == ssl::error::stream_truncated ? error_code{} : ec);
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
        if (_stream) {
            beast::get_lowest_layer(*_stream).socket().close(ignored);
        }
        _outbox.clear();
        _write_in_flight = false;

        if (_callbacks.on_close) {
            _callbacks.on_close(info);
        }

        // Makes run() return now. When an operation fails, Beast leaves its handshake or ping
        // timer armed, and run() would otherwise wait for it to expire, up to 30 seconds. The
        // stale timer does nothing when it fires, and goes away with the io_context.
        _io.stop();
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
