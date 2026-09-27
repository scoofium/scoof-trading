#pragma once

#include <chrono>
#include <string_view>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include "Outbox.h"
#include "StagingQueue.h"
#include "ws/WSClient.h"

namespace scoof::ws::detail {
    // One WebSocket connection and the event loop that drives it.
    //
    // Everything runs on the event loop thread only, except stage() and request_close(),
    // which touch only `_staging`.
    //
    // Beast allows one read and one write in flight at a time. The read loop starts once
    // the handshake is done and runs until the connection ends; frames to send wait in
    // `_outbox` and go out one after another. Once finished, handlers that complete late
    // do nothing.
    class Session final {
    public:
        Session();

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        [[nodiscard]]
        boost::asio::io_context& io() noexcept {
            return _io;
        }

        void connect(Endpoint endpoint, Callbacks callbacks, Options options);

        // send() from the event loop thread.
        void send(std::string_view text);

        // send() from any other thread.
        void stage(std::string_view text);

        // Records close() at once, so that frames sent after it are dropped, though the
        // close itself runs later on the event loop.
        void request_close();

        void close();

    private:
        using error_code = boost::system::error_code;
        using tcp = boost::asio::ip::tcp;

        void on_resolve(error_code ec, const tcp::resolver::results_type& results);
        void on_connect(error_code ec);
        void on_tls_handshake(error_code ec);
        void on_handshake(error_code ec);

        void read();
        void on_read(error_code ec);

        // Moves the frames staged by other threads into the outbox.
        void drain();

        // Starts the next write unless one is in flight already.
        void write_next();
        void on_write(error_code ec);

        // Sends the close frame once the last queued write is out.
        void start_close_if_idle();

        void finish(error_code ec);

        static constexpr auto HANDSHAKE_TIMEOUT = std::chrono::seconds(30);

        boost::asio::io_context _io;
        boost::asio::ssl::context _tls;
        tcp::resolver _resolver;
        boost::beast::websocket::stream<boost::beast::ssl_stream<boost::beast::tcp_stream>> _stream;

        Endpoint _endpoint;
        Callbacks _callbacks;
        Options _options;
        boost::beast::flat_buffer _inbox;

        Outbox _outbox;
        bool _write_in_flight{false};

        StagingQueue _staging;

        bool _started{false};
        bool _open{false};
        bool _closing{false};
        bool _close_sent{false};
        bool _finished{false};
    };
}
