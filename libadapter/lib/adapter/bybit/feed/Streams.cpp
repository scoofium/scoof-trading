#include "adapter/bybit/feed/Streams.h"

#include <chrono>
#include <span>
#include <string>
#include <utility>

#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/bybit/protocol/Requests.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    ws::WSEndpoint public_stream_endpoint(const api::Category category, const Environment environment) {
        return {
            .host = std::string(environment == Environment::testnet ? api::TESTNET_STREAM_HOST : api::MAINNET_STREAM_HOST),
            .target = api::public_stream_path(category),
        };
    }

    StreamProtocol public_stream_protocol() {
        return {
            .subscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::subscribe(topics, id); },
            .unsubscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::unsubscribe(topics, id); },
            .max_topics_per_frame = 10,
            .ping = api::ping(),
            .ping_interval = std::chrono::seconds(20),
        };
    }

    ws::WSEndpoint private_stream_endpoint(const Environment environment) {
        const std::string_view host = environment == Environment::testnet ? api::TESTNET_STREAM_HOST
                                      : environment == Environment::demo  ? api::DEMO_STREAM_HOST
                                                                          : api::MAINNET_STREAM_HOST;
        return {
            .host = std::string(host),
            .target = std::string(api::PRIVATE_STREAM_PATH),
        };
    }

    StreamProtocol private_stream_protocol(std::function<std::string()> login) {
        StreamProtocol protocol = public_stream_protocol();
        protocol.login = std::move(login);
        return protocol;
    }
}
