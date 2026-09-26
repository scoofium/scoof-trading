#pragma once

#include <memory>
#include <string>
#include <string_view>

namespace scoof::ws {
    struct Endpoint final {
        std::string host;
        std::string port = "443";
        std::string target = "/";
    };

    // Blocking WebSocket client over TLS (Boost.Beast + BoringSSL).
    //
    // The server certificate is checked against the system CA store and the host name.
    // Every operation throws boost::system::system_error on failure.
    class WebSocketClient final {
    public:
        WebSocketClient();
        ~WebSocketClient();

        WebSocketClient(const WebSocketClient&) = delete;
        WebSocketClient& operator=(const WebSocketClient&) = delete;

        // Resolves, connects, and performs the TLS and WebSocket handshakes.
        void connect(const Endpoint& endpoint);

        // Sends one text frame.
        void send(std::string_view text);

        // Blocks until a whole message has arrived and returns its payload.
        [[nodiscard]]
        std::string receive();

        // Sends a close frame and waits for the server to acknowledge it.
        void close();

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
