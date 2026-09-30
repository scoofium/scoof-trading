#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <string_view>
#include <system_error>

#include "WSCallbacks.h"
#include "WSOptions.h"
#include "WSEndpoint.h"

namespace scoof::ws {
    namespace detail {
        class Session;
    }

    // Asynchronous WebSocket client over TLS (Boost.Beast + BoringSSL).
    //
    // The client owns its event loop: nothing happens, and no callback runs, until
    // run() or poll() is called, and callbacks run on the thread that calls them.
    // connect(), send() and close() only queue work, so they may be called from any thread
    // and from inside callbacks. send() is cheapest from inside callbacks, where it skips
    // the hand-off to the event loop.
    //
    // The server certificate is checked against the host name and the CA certificates in
    // WSOptions if given, else the system CA store, falling back to Mozilla's CA certificates
    // built into the library when the system has none (as on Windows).
    //
    // Once open, a connection that has gone silent is detected with pings, see Options.
    class WSClient final {
    public:
        ~WSClient();

        WSClient(const WSClient&) = delete;
        WSClient& operator=(const WSClient&) = delete;
        WSClient(WSClient&&) noexcept;
        WSClient& operator=(WSClient&&) noexcept;

        // Sets up TLS, loading the CA store on the calling thread, then starts resolving,
        // connecting and the TLS and WebSocket handshakes. A client connects once; create a
        // new one to reconnect.
        //
        // Returns an error when TLS cannot be set up, e.g. the CA certificates in `options`
        // cannot be loaded, or SSL_CERT_FILE or SSL_CERT_DIR names something that does not
        // exist.
        [[nodiscard]]
        static std::expected<WSClient, std::error_code> connect(WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options = {});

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
        WSClient(WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options);

        std::unique_ptr<detail::Session> _session;
    };
}
