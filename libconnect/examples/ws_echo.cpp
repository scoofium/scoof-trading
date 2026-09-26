// Connects to a WebSocket echo server, sends one message and prints what comes back.
//
// Usage: ws_echo [host] [target] [message]
//   defaults: echo.websocket.org / "hello from scoof"

#include <print>
#include <string>

#include "ws/WebSocketClient.h"

int main(const int argc, char** argv) {
    scoof::ws::Endpoint endpoint{
        .host = argc > 1 ? argv[1] : "echo.websocket.org",
        .target = argc > 2 ? argv[2] : "/",
    };
    const std::string message = argc > 3 ? argv[3] : "hello from scoof";

    const scoof::ws::WebSocketClient client;
    int exit_code = 0;

    client.connect(std::move(endpoint), {
        .on_open = [&] {
            std::println("connected");
            client.send(message);
            std::println("> {}", message);
        },
        // echo.websocket.org greets first ("Request served by ..."), so wait for our echo.
        .on_message = [&](const std::string_view reply) {
            std::println("< {}", reply);
            if (reply == message) {
                client.close();
            }
        },
        .on_close = [&](const std::error_code ec) {
            if (ec) {
                std::println(stderr, "error: {}", ec.message());
                exit_code = 1;
            } else {
                std::println("closed");
            }
        },
    });

    client.run();
    return exit_code;
}
