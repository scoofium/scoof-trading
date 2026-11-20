#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>

#include "connect/io/details/ContextImpl.h"
#include "connect/tls/TlsContext.h"
#include "connect/ws/WSCallbacks.h"
#include "connect/ws/WSEndpoint.h"
#include "connect/ws/WSOptions.h"
#include "connect/ws/details/Outbox.h"
#include "connect/ws/details/StagingQueue.h"
#include "connect/ws/error/WSCloseInfo.h"
#include "connect/ws/error/WSStage.h"

namespace scoof::ws::detail {
    // One connection. Its handlers each hold a reference to it, so that it stays alive until the
    // last of them has run, even once the WSClient is gone.
    class Session final: public std::enable_shared_from_this<Session> {
    public:
        Session(io::detail::ContextImpl& context, WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options);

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

        // Starts connecting with the TLS context WSClient::connect() got on the caller's thread.
        void connect(std::shared_ptr<boost::asio::ssl::context> tls);

        // send() from the event loop thread.
        void send(std::string_view text);

        // send() from any other thread.
        void stage(std::string_view text);

        // Records close() at once, so that frames sent after it are dropped, though the
        // close itself runs later on the event loop.
        void request_close();

        void close();

        // Ends the connection without calling back: the WSClient is being destroyed.
        void abandon();

        // Whether a callback is running: the only time a WSConnection may be used.
        [[nodiscard]]
        bool calling_back() const noexcept {
            return _calling_back;
        }

    private:
        using error_code = boost::system::error_code;
        using tcp = boost::asio::ip::tcp;
        using Clock = std::chrono::steady_clock;
        using Stream = boost::beast::websocket::stream<boost::beast::ssl_stream<boost::beast::tcp_stream>>;

        void on_resolve(error_code ec, const tcp::resolver::results_type& results);
        void connect_next();
        void on_connect(error_code ec);
        void on_tls_handshake(error_code ec);
        void on_handshake(const error_code &ec);

        void read();
        void on_read(error_code ec);

        // Detects a silent connection: checks every quarter of the idle timeout, pings once
        // nothing has arrived for two checks, and fails once nothing has for four, so after
        // between three quarters and all of the idle timeout.
        void watch_idle();
        void on_idle_check(error_code ec);
        void on_ping(error_code ec);

        // Moves the frames staged by other threads into the outbox.
        void drain();

        // Starts the next write unless one is in flight already.
        void write_next();
        void on_write(error_code ec);

        // Sends the close frame once the last queued write is out.
        void start_close_if_idle();

        void finish(error_code ec);

        // Ends the connection and reports `info` through on_close.
        void finish_with(const WSCloseInfo& info);

        // Calls `callback` unless the client is gone. The client may be destroyed from inside
        // the callback, which must then not be destroyed while it runs: the callbacks are let
        // go of once it has returned.
        template<typename Callback, typename... Args>
        void call_back(const Callback& callback, Args&&... args);

        // How the connection ended, given the error that ended it.
        [[nodiscard]]
        WSCloseInfo describe_close(error_code ec) const;

        static constexpr auto HANDSHAKE_TIMEOUT = std::chrono::seconds(30);
        static constexpr int IDLE_CHECKS = 4; // per idle timeout
        static constexpr std::size_t WRITE_BUFFER_SIZE = 16 * 1024;

        io::detail::ContextImpl& _context;
        boost::asio::io_context& _io;
        tcp::resolver _resolver;
        // Being connected to, the address families alternating; the attempt is the index.
        std::vector<tcp::endpoint> _endpoints;
        std::size_t _attempt = 0;
        Clock::time_point _connect_deadline{};
        // Shared with the context's other clients of the same CA settings; null until connect().
        std::shared_ptr<boost::asio::ssl::context> _tls;
        std::unique_ptr<Stream> _stream;

        WSEndpoint _endpoint;
        WSCallbacks _callbacks;
        WSOptions _options;
        boost::beast::flat_buffer _inbox;
        // Beast's own idle timeout re-arms its timer on every read, which costs a cancelled
        // wait and a timerfd update per message; this timer instead fires a few times per
        // idle timeout and checks whether anything arrived in between.
        boost::asio::steady_timer _idle_timer;
        bool _heard{false};          // something arrived since the last idle check
        int _silent_checks{0};       // idle checks in a row that found nothing had arrived
        bool _ping_in_flight{false}; // an idle check sent a ping that is not out yet
        boost::beast::websocket::response_type _upgrade_response;

        Outbox _outbox;
        bool _write_in_flight{false};

        StagingQueue _staging;

        WSStage _stage{WSStage::resolve};
        bool _started{false};
        bool _open{false};
        bool _closing{false};
        bool _close_sent{false};
        bool _finished{false};
        bool _calling_back{false};
        bool _abandoned{false}; // the WSClient is gone: no more callbacks
    };
}
