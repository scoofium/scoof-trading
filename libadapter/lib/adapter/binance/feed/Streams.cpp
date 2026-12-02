#include "adapter/binance/feed/Streams.h"

#include <charconv>
#include <cstdint>
#include <span>
#include <string>
#include <system_error>

#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/Requests.h"

namespace scoof::adapter::binance {
    namespace api = scoof::binance;

    namespace {
        // The connection's request id, its decimal text, as Binance takes it: a whole number. An
        // unsubscribe has none, and its answer is not read, so it is 0.
        [[nodiscard]]
        std::uint64_t request_number(const std::string_view id) noexcept {
            std::uint64_t number = 0;
            const auto read = std::from_chars(id.data(), id.data() + id.size(), number);
            return read.ec == std::errc{} ? number : 0;
        }
    }

    ws::WSEndpoint market_stream_endpoint(const MarketRoute route, const Environment environment) {
        return {
            .host = std::string(stream_host(environment)),
            .target = std::string(route == MarketRoute::Public ? api::PUBLIC_STREAM_PATH : api::MARKET_STREAM_PATH),
        };
    }

    StreamProtocol market_stream_protocol() {
        return {
            .subscribe = [](const std::span<const std::string> streams, const std::string_view id) { return api::subscribe(streams, request_number(id)); },
            .unsubscribe = [](const std::span<const std::string> streams, const std::string_view id) { return api::unsubscribe(streams, request_number(id)); },
            .max_topics_per_frame = 50,
        };
    }

    ws::WSEndpoint private_stream_endpoint(const std::string_view listen_key, const Environment environment) {
        return {
            .host = std::string(stream_host(environment)),
            .target = api::private_stream_path(listen_key),
        };
    }
}
