#include "WSClient.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <utility>
#include <vector>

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

    // Guards only a few pointer swaps or a memcpy, so spinning beats a mutex's syscalls.
    class SpinLock final {
    public:
        void lock() noexcept {
            while (_flag.test_and_set(std::memory_order_acquire)) {
                while (_flag.test(std::memory_order_relaxed)) {
#if defined(__x86_64__) || defined(__i386__)
                    __builtin_ia32_pause();
#endif
                }
            }
        }

        void unlock() noexcept {
            _flag.clear(std::memory_order_release);
        }

    private:
        std::atomic_flag _flag;
    };

    // Text frames packed back to back into one byte buffer. clear() keeps the capacity,
    // so a queue that is reused stops allocating once it has grown to fit the traffic.
    class FrameQueue final {
    public:
        void push(const std::string_view frame) {
            _bytes.append(frame);
            _sizes.push_back(frame.size());
        }

        // Moves all of `other`'s frames to the back of this queue, leaving `other` empty.
        void take(FrameQueue& other) {
            if (empty()) {
                swap(other);
            } else {
                _bytes.append(other._bytes);
                _sizes.insert(_sizes.end(), other._sizes.begin(), other._sizes.end());
            }
            other.clear();
        }

        void swap(FrameQueue& other) noexcept {
            _bytes.swap(other._bytes);
            _sizes.swap(other._sizes);
        }

        void clear() noexcept {
            _bytes.clear();
            _sizes.clear();
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _sizes.empty();
        }

        [[nodiscard]]
        std::size_t count() const noexcept {
            return _sizes.size();
        }

        [[nodiscard]]
        std::string_view frame(const std::size_t index, const std::size_t offset) const noexcept {
            return {_bytes.data() + offset, _sizes[index]};
        }

    private:
        std::string _bytes;
        std::vector<std::size_t> _sizes;
    };

    // Everything below runs on the event loop thread only, except stage(), which touches
    // only `staged`, `drain_posted` and `close_requested`.
    //
    // Beast allows one read and one write in flight at a time. The read loop starts once
    // the handshake is done and runs until the connection ends. Frames to send wait in
    // `pending`; when nothing is in flight, pending becomes `writing`, whose frames go out
    // one after another. Keeping them apart means frames are appended to one buffer while
    // Beast reads from the other. Once finished, handlers that complete late do nothing.
    //
    // Frames sent from other threads are copied into `staged` under `staged_lock`, and a
    // single drain is posted per batch to move them into pending.
    struct WSClient::Impl final {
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

        // send() from the event loop thread.
        void send(const std::string_view text) {
            if (close_requested.load(std::memory_order_relaxed) || finished) {
                return;
            }

            // Frames this thread staged before it started running the loop go first.
            if (drain_posted.load(std::memory_order_acquire)) {
                drain();
            }

            pending.push(text);
            if (open) {
                write_next();
            }
        }

        // send() from any other thread.
        void stage(const std::string_view text) {
            bool post_drain = false;
            {
                std::lock_guard lock(staged_lock);
                if (close_requested.load(std::memory_order_relaxed)) {
                    return;
                }

                staged.push(text);
                post_drain = !drain_posted.exchange(true, std::memory_order_relaxed);
            }

            if (post_drain) {
                asio::post(io, [this] { drain(); });
            }
        }

        void drain() {
            {
                std::lock_guard lock(staged_lock);
                drain_posted.store(false, std::memory_order_relaxed);
                if (finished) {
                    staged.clear();
                    return;
                }
                pending.take(staged);
            }

            if (open) {
                write_next();
            }
        }

        // Records close() at once, so that frames sent after it are dropped, though the
        // close itself runs later on the event loop.
        void request_close() {
            std::lock_guard lock(staged_lock);
            close_requested.store(true, std::memory_order_relaxed);
        }

        // Starts the next write unless one is in flight already.
        void write_next() {
            if (write_in_flight || finished) {
                return;
            }

            if (write_index == writing.count()) {
                writing.clear();
                write_index = 0;
                write_offset = 0;
                writing.swap(pending);
            }

            if (write_index == writing.count()) {
                if (closing) {
                    start_close_if_idle();
                }
                return;
            }

            write_in_flight = true;
            const auto frame = writing.frame(write_index, write_offset);
            stream.async_write(asio::buffer(frame), [this](const error_code ec, std::size_t) {
                on_write(ec);
            });
        }

        void on_write(const error_code ec) {
            if (ec) {
                return finish(ec);
            }

            write_in_flight = false;
            write_offset += writing.frame(write_index, write_offset).size();
            ++write_index;
            write_next();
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
            if (close_sent || write_in_flight || !pending.empty() || finished) {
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
            pending.clear();
            writing.clear();
            write_index = 0;
            write_offset = 0;
            write_in_flight = false;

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

        FrameQueue pending;
        FrameQueue writing;
        std::size_t write_index{0};  // next frame of `writing` to send
        std::size_t write_offset{0}; // where it starts in writing's bytes
        bool write_in_flight{false};

        SpinLock staged_lock;
        FrameQueue staged;
        std::atomic<bool> drain_posted{false};
        std::atomic<bool> close_requested{false};

        bool started{false};
        bool open{false};
        bool closing{false};
        bool close_sent{false};
        bool finished{false};
    };

    WSClient::WSClient():
        _impl(std::make_unique<Impl>()) {}

    WSClient::~WSClient() = default;

    void WSClient::connect(Endpoint endpoint, Callbacks callbacks) const {
        asio::post(_impl->io, [impl = _impl.get(), endpoint = std::move(endpoint), callbacks = std::move(callbacks)]() mutable {
            impl->connect(std::move(endpoint), std::move(callbacks));
        });
    }

    void WSClient::send(const std::string_view text) const {
        if (_impl->io.get_executor().running_in_this_thread()) {
            _impl->send(text);
        } else {
            _impl->stage(text);
        }
    }

    void WSClient::close() const {
        _impl->request_close();
        asio::post(_impl->io, [impl = _impl.get()] {
            impl->close();
        });
    }

    void WSClient::run() const {
        _impl->io.restart();
        _impl->io.run();
    }

    std::size_t WSClient::poll() const {
        _impl->io.restart();
        return _impl->io.poll();
    }

    void WSClient::stop() const {
        _impl->io.stop();
    }
}
