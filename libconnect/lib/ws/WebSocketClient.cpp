#include "WebSocketClient.h"

#include <chrono>
#include <deque>
#include <utility>

#include <boost/asio/connect.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include <openssl/ssl.h>

namespace scoof::ws {
    namespace asio = boost::asio;
    namespace beast = boost::beast;
    namespace websocket = beast::websocket;
    namespace ssl = asio::ssl;
    using tcp = asio::ip::tcp;
    using boost::system::error_code;

    // Must be fully set up before a stream is built from it: the SSL object copies the
    // verify mode when it is created, so later changes would not apply.
    static ssl::context make_tls_context() {
        ssl::context tls(ssl::context::tls_client);
        tls.set_verify_mode(ssl::verify_peer);
        tls.set_default_verify_paths(); // honours SSL_CERT_FILE / SSL_CERT_DIR
        // BoringSSL's built-in default is /etc/ssl/cert.pem, which most Linux distributions lack.
        error_code ignored;
        tls.add_verify_path("/etc/ssl/certs", ignored);
        return tls;
    }

    // Everything below runs on the event loop thread only, so no state needs locking.
    //
    // Beast allows one read and one write in flight at a time. The read loop starts once
    // the handshake is done and runs until the connection ends; writes are queued in
    // outbox and sent one after another. Once finished, handlers that complete late do nothing.
    struct WebSocketClient::Impl final {
        Impl():
            tls(make_tls_context()),
            resolver(io),
            stream(io, tls) {}

        void connect(Endpoint ep, Callbacks cbs) {
            if (started) {
                return;
            }

            started = true;
            endpoint = std::move(ep);
            callbacks = std::move(cbs);
            resolver.async_resolve(endpoint.host, endpoint.port, [this](const error_code ec, const tcp::resolver::results_type& results) {
                on_resolve(ec, results);
            });
        }

        void on_resolve(const error_code ec, const tcp::resolver::results_type& results) {
            if (finished || ec) {
                return finish(ec);
            }

            beast::get_lowest_layer(stream).expires_after(HANDSHAKE_TIMEOUT);
            beast::get_lowest_layer(stream).async_connect(results, [this](const error_code ec, const tcp::endpoint&) {
                on_connect(ec);
            });
        }

        void on_connect(const error_code ec) {
            if (finished || ec) {
                return finish(ec);
            }

            auto& tls_stream = stream.next_layer();
            // SNI, required by most hosts behind a CDN.
            if (!SSL_set_tlsext_host_name(tls_stream.native_handle(), endpoint.host.c_str())) {
                return finish(error_code(static_cast<int>(ERR_get_error()), asio::error::get_ssl_category()));
            }

            tls_stream.set_verify_callback(ssl::host_name_verification(endpoint.host));
            tls_stream.async_handshake(ssl::stream_base::client, [this](const error_code ec) {
                on_tls_handshake(ec);
            });
        }

        void on_tls_handshake(const error_code ec) {
            if (finished || ec) {
                return finish(ec);
            }

            // From here the WebSocket stream keeps its own timeouts and keep-alive pings.
            beast::get_lowest_layer(stream).expires_never();
            stream.set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));
            stream.async_handshake(endpoint.host, endpoint.target, [this](const error_code ec) {
                on_handshake(ec);
            });
        }

        void on_handshake(const error_code ec) {
            if (finished || ec) {
                return finish(ec);
            }

            open = true;
            stream.text(true);
            if (callbacks.on_open) {
                callbacks.on_open();
            }

            read();
            write_next(); // frames sent before the handshake finished
        }

        void read() {
            stream.async_read(inbox, [this](const error_code ec, std::size_t) {
                on_read(ec);
            });
        }

        void on_read(const error_code ec) {
            if (ec) {
                // During our own close the read is expected to fail; the close handler reports.
                if (!closing) {
                    finish(ec);
                }
                return;
            }

            if (callbacks.on_message) {
                const auto data = inbox.cdata();
                callbacks.on_message(std::string_view(static_cast<const char*>(data.data()), data.size()));
            }

            inbox.clear();
            if (!finished) {
                read();
            }
        }

        void send(std::string text) {
            if (closing || finished) {
                return;
            }

            outbox.push_back(std::move(text));
            if (open && outbox.size() == 1) {
                write_next();
            }
        }

        void write_next() {
            if (outbox.empty() || finished) {
                return;
            }

            stream.async_write(asio::buffer(outbox.front()), [this](const error_code ec, std::size_t) {
                on_write(ec);
            });
        }

        void on_write(const error_code ec) {
            if (ec) {
                return finish(ec);
            }

            outbox.pop_front();
            if (closing) {
                start_close_if_idle();
            } else {
                write_next();
            }
        }

        void close() {
            if (closing || finished) {
                return;
            }

            closing = true;
            if (!started) {
                return finish({});
            }

            if (!open) {
                // Still connecting: abort, rather than finishing a handshake nobody wants.
                return finish(asio::error::operation_aborted);
            }

            start_close_if_idle();
        }

        // Sends the close frame once the last queued write is out.
        void start_close_if_idle() {
            if (close_sent || !outbox.empty() || finished) {
                return;
            }

            close_sent = true;
            stream.async_close(websocket::close_code::normal, [this](const error_code ec) {
                // Many servers drop TCP right after the close frame without a TLS close_notify;
                // the WebSocket session has ended cleanly by then, so that is not an error.
                finish(ec == ssl::error::stream_truncated ? error_code{} : ec);
            });
        }

        void finish(error_code ec) {
            if (finished) {
                return;
            }

            finished = true;
            if (ec == websocket::error::closed) {
                ec = {}; // the server closed the session cleanly
            }

            // Cancels whatever is still in flight; those handlers then see `finished`.
            error_code ignored;
            resolver.cancel();
            beast::get_lowest_layer(stream).socket().close(ignored);
            outbox.clear();

            if (callbacks.on_close) {
                callbacks.on_close(ec);
            }
        }

        static constexpr auto HANDSHAKE_TIMEOUT = std::chrono::seconds(30);

        asio::io_context io;
        ssl::context tls;
        tcp::resolver resolver;
        websocket::stream<beast::ssl_stream<beast::tcp_stream>> stream;

        Endpoint endpoint;
        Callbacks callbacks;
        beast::flat_buffer inbox;
        std::deque<std::string> outbox;

        bool started{false};
        bool open{false};
        bool closing{false};
        bool close_sent{false};
        bool finished{false};
    };

    WebSocketClient::WebSocketClient():
        _impl(std::make_unique<Impl>()) {}

    WebSocketClient::~WebSocketClient() = default;

    void WebSocketClient::connect(Endpoint endpoint, Callbacks callbacks) const {
        asio::post(_impl->io, [impl = _impl.get(), endpoint = std::move(endpoint), callbacks = std::move(callbacks)]() mutable {
            impl->connect(std::move(endpoint), std::move(callbacks));
        });
    }

    void WebSocketClient::send(std::string text) const {
        asio::post(_impl->io, [impl = _impl.get(), text = std::move(text)]() mutable {
            impl->send(std::move(text));
        });
    }

    void WebSocketClient::close() const {
        asio::post(_impl->io, [impl = _impl.get()] {
            impl->close();
        });
    }

    void WebSocketClient::run() const {
        _impl->io.restart();
        _impl->io.run();
    }

    std::size_t WebSocketClient::poll() const {
        _impl->io.restart();
        return _impl->io.poll();
    }

    void WebSocketClient::stop() const {
        _impl->io.stop();
    }
}
