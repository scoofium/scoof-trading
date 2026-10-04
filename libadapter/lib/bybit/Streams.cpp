#include "Streams.h"

#include <chrono>
#include <span>
#include <string>

#include "bybit/Endpoints.h"
#include "bybit/Requests.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    ws::WSEndpoint public_stream_endpoint(const api::Category category, const bool testnet) {
        return {
            .host = std::string(testnet ? api::TESTNET_STREAM_HOST : api::MAINNET_STREAM_HOST),
            .target = api::public_stream_path(category),
        };
    }

    StreamProtocol public_stream_protocol() {
        return {
            .subscribe = [](const std::span<const std::string> topics) { return api::subscribe(topics); },
            .unsubscribe = [](const std::span<const std::string> topics) { return api::unsubscribe(topics); },
            .max_topics_per_frame = 10,
            .ping = api::ping(),
            .ping_interval = std::chrono::seconds(20),
        };
    }
}
