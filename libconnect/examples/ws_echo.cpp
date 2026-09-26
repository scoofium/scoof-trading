// Connects to a WebSocket echo server, sends one message and prints what comes back.
//
// Usage: ws_echo [host] [target] [message]
//   defaults: echo.websocket.org / "hello from scoof"

#include <exception>
#include <print>

#include "ws/WebSocketClient.h"

int main(const int argc, char** argv) {
    const scoof::ws::Endpoint endpoint{
        .host = argc > 1 ? argv[1] : "echo.websocket.org",
        .target = argc > 2 ? argv[2] : "/",
    };
    const std::string_view message = argc > 3 ? argv[3] : "hello from scoof";

    try {
        scoof::ws::WebSocketClient client;
        client.connect(endpoint);
        std::println("connected to wss://{}:{}{}", endpoint.host, endpoint.port, endpoint.target);

        client.send(message);
        std::println("> {}", message);

        // echo.websocket.org greets first ("Request served by ..."), so read until our echo shows up.
        for (int i = 0; i < 2; ++i) {
            const std::string reply = client.receive();
            std::println("< {}", reply);
            if (reply == message) {
                break;
            }
        }

        client.close();
    } catch (const std::exception& e) {
        std::println(stderr, "error: {}", e.what());
        return 1;
    }
    return 0;
}
