#pragma once

#include <expected>
#include <memory>
#include <string_view>
#include <system_error>

#include "WSCallbacks.h"
#include "WSOptions.h"
#include "WSEndpoint.h"
#include "io/IOContext.h"

namespace scoof::ws {
    namespace detail {
        class Session;
    }

    // Asynchronous WebSocket client over TLS (Boost.Beast + BoringSSL).
    //
    // The client runs on the IOContext it was made on, which it shares with other clients and
    // timers: nothing happens, and no callback runs, until the context's run() or poll() is
    // called, and callbacks run on that thread. connect(), send() and close() only queue work,
    // so they may be called from any thread and from inside callbacks. send() is cheapest from
    // inside callbacks, where it skips the hand-off to the event loop.
    //
    // Destroying the client ends the connection without calling back, so its callbacks may refer
    // to things destroyed with it. Destroy it on the context's thread, or while no thread runs
    // the context.
    //
    // The server certificate is checked against the host name and the CA certificates in
    // WSOptions if given, else the system CA store, falling back to Mozilla's CA certificates
    // built into the library when the system has none (as on Windows).
    //
    // Once open, a connection that has gone silent is detected with pings, see WSOptions.
    class WSClient final {
    public:
        ~WSClient();

        WSClient(const WSClient&) = delete;
        WSClient& operator=(const WSClient&) = delete;
        WSClient(WSClient&&) noexcept;
        WSClient& operator=(WSClient&& other) noexcept;

        // Sets up TLS, loading the CA store on the calling thread unless a client of the same
        // CA settings has, then starts resolving, connecting and the TLS and WebSocket
        // handshakes on `context`. A client connects once; create a new one to reconnect.
        //
        // Returns an error when TLS cannot be set up, e.g. the CA certificates in `options`
        // cannot be loaded, or SSL_CERT_FILE or SSL_CERT_DIR names something that does not
        // exist.
        [[nodiscard]]
        static std::expected<WSClient, std::error_code> connect(const io::IOContext& context, WSEndpoint endpoint, WSCallbacks callbacks, WSOptions options = {});

        // Queues a copy of one text frame. Frames from one thread go out in order; ignored
        // once close() was called or the connection has ended. The copy goes into reused
        // buffers, so once they have grown to fit the traffic, sending does not allocate.
        void send(std::string_view text) const;

        // Sends a close frame once the queued frames are out; on_close follows when the
        // server acknowledges it.
        void close() const;

    private:
        explicit WSClient(std::shared_ptr<detail::Session> session) noexcept;

        // Ends the connection without calling back, and lets go of it.
        void release() noexcept;

        std::shared_ptr<detail::Session> _session;
    };
}
