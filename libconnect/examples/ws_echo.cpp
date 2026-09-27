// Connects to a WebSocket echo server, sends one message and prints what comes back.
//
// Usage: ws_echo [host] [target] [message]
//   defaults: echo.websocket.org / "hello from scoof"

#include <print>
#include <string>
#include <system_error>

#include "ws/WSClient.h"

namespace {
    int run(const int argc, char** argv) {
        scoof::ws::WSEndpoint endpoint{
            .host = argc > 1 ? argv[1] : "echo.websocket.org",
            .target = argc > 2 ? argv[2] : "/",
        };
        const std::string message = argc > 3 ? argv[3] : "hello from scoof";

        const scoof::ws::WSClient client;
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
            .on_close = [&](const scoof::ws::WSCloseInfo& info) {
                if (!info.error) {
                    std::println("closed");
                    return;
                }

                exit_code = 1;
                std::println(stderr, "error: {} ({})", info.error.message(), info.cause.message());
                if (info.close_code != 0) {
                    std::println(stderr, "server close frame: {} {}", info.close_code, info.close_reason);
                }
                if (info.http_status != 0) {
                    std::println(stderr, "HTTP {}: {}", info.http_status, info.http_body);
                }
            },
        });

        client.run();
        return exit_code;
    }
}

int main(const int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::system_error& e) {
        // WSClient's constructor throws when TLS cannot be set up, e.g. without CA certificates.
        std::println(stderr, "error: {}", e.what());
        return 1;
    }
}
