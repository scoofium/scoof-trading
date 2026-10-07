#include "Streams.h"

#include <chrono>
#include <span>
#include <vector>

#include "okx/Endpoints.h"
#include "okx/Requests.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    namespace {
        ws::WSEndpoint endpoint(const std::string_view path, const bool demo) {
            return {
                .host = std::string(demo ? api::DEMO_STREAM_HOST : api::STREAM_HOST),
                .port = std::string(api::STREAM_PORT),
                .target = std::string(path),
            };
        }

        // The channels `topics` name, see topic().
        std::vector<api::ChannelArg> channels(const std::span<const std::string> topics) {
            std::vector<api::ChannelArg> out;
            out.reserve(topics.size());
            for (const std::string_view named: topics) {
                const auto colon = named.find(':');
                out.push_back({.channel = std::string(named.substr(0, colon)),
                               .inst_id = colon == std::string_view::npos ? std::string() : std::string(named.substr(colon + 1))});
            }
            return out;
        }
    }

    ws::WSEndpoint public_stream_endpoint(const bool demo) {
        return endpoint(api::PUBLIC_STREAM_PATH, demo);
    }

    ws::WSEndpoint business_stream_endpoint(const bool demo) {
        return endpoint(api::BUSINESS_STREAM_PATH, demo);
    }

    std::string topic(const std::string_view channel, const std::string_view inst_id) {
        std::string out;
        out.reserve(channel.size() + 1 + inst_id.size());
        out += channel;
        out += ':';
        out += inst_id;
        return out;
    }

    StreamProtocol stream_protocol() {
        return {
            .subscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::subscribe(channels(topics), id); },
            .unsubscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::unsubscribe(channels(topics), id); },
            .max_topics_per_frame = 50,
            .ping = std::string(api::PING),
            .ping_interval = std::chrono::seconds(20),
        };
    }
}
