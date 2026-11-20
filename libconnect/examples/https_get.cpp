// Fetches one page over HTTPS and prints its status, headers and body.
//
// Usage: https_get [host] [target]
//   defaults: api.binance.com /api/v3/time

#include <print>
#include <string>

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"

int main(const int argc, char** argv) {
    const std::string host = argc > 1 ? argv[1] : "api.binance.com";
    const std::string target = argc > 2 ? argv[2] : "/api/v3/time";

    const scoof::io::IOContext context;
    auto created = scoof::https::HttpsClient::create(context, {.host = host});
    if (!created) {
        std::println(stderr, "error: {}", created.error().message());
        return 1;
    }

    const auto& client = *created;
    int exit_code = 0;
    client.request({.target = target}, [&](scoof::https::HttpsResult result, scoof::https::HttpsConnection) {
        if (result) {
            std::println("HTTP {}", result->status);
            for (const auto& [name, value]: result->headers) {
                std::println("{}: {}", name, value);
            }
            std::println("\n{}", result->body);
        } else {
            exit_code = 1;
            std::println(stderr, "error: {} ({})", result.error().error.message(), result.error().cause.message());
        }
        context.stop();
    });
    context.run();
    return exit_code;
}
