#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace scoof::ws {
    namespace detail {
        class Session;
    }

    struct Endpoint final {
        std::string host;
        std::string port = "443";
        std::string target = "/";
    };

    struct Callbacks final {
        // The TLS and WebSocket handshakes have completed; send() may be used from now on.
        std::function<void()> on_open;
        // One whole message. The view is only valid for the duration of the call.
        std::function<void(std::string_view)> on_message;
        // Called exactly once when the connection ends: an empty code for a clean close
        // (by either side), otherwise the error that ended it, including a failed connect.
        std::function<void(std::error_code)> on_close;
    };

    struct Options final {
        // The connection ends with a timeout error once nothing has arrived for this long.
        // After half of it without traffic, the client pings the server to provoke a reply.
        std::chrono::milliseconds idle_timeout = std::chrono::seconds(10);
    };

    // Asynchronous WebSocket client over TLS (Boost.Beast + BoringSSL).
    //
    // The client owns its event loop: nothing happens, and no callback runs, until
    // run() or poll() is called, and callbacks run on the thread that calls them.
    // connect(), send() and close() only queue work, so they may be called from any thread
    // and from inside callbacks. send() is cheapest from inside callbacks, where it skips
    // the hand-off to the event loop.
    //
    // The server certificate is checked against the system CA store and the host name.
    //
    // Once open, a connection that has gone silent is detected with pings, see Options.
    class WSClient final {
    public:
        WSClient();
        ~WSClient();

        WSClient(const WSClient&) = delete;
        WSClient& operator=(const WSClient&) = delete;

        // Starts resolving, connecting and the TLS and WebSocket handshakes.
        // A client connects once; create a new one to reconnect.
        void connect(Endpoint endpoint, Callbacks callbacks, Options options = {}) const;

        // Queues a copy of one text frame. Frames from one thread go out in order; ignored
        // once close() was called or the connection has ended. The copy goes into reused
        // buffers, so once they have grown to fit the traffic, sending does not allocate.
        void send(std::string_view text) const;

        // Sends a close frame once the queued frames are out; on_close follows when the
        // server acknowledges it.
        void close() const;

        // Runs the event loop until the connection has ended or stop() is called.
        void run() const;

        // Runs whatever is ready without blocking and returns the number of handlers run.
        // Meant for an existing busy-poll loop.
        [[nodiscard]]
        std::size_t poll() const;

        // Makes a run() in progress return as soon as possible.
        void stop() const;

    private:
        std::unique_ptr<detail::Session> _session;
    };
}
