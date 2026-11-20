#include "adapter/okx/feed/Streams.h"

#include <chrono>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/okx/protocol/Channels.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/Requests.h"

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

        // Whether OKX serves `channel` for every instrument of a type, named in place of an inst_id.
        bool of_a_type(const std::string_view channel) noexcept {
            return channel == api::LIQUIDATION_ORDERS;
        }

        // "<channel>:<rest>" as the channel and the rest, which is empty without a colon.
        std::pair<std::string, std::string> split(const std::string_view named) {
            const auto colon = named.find(':');
            return {std::string(named.substr(0, colon)), colon == std::string_view::npos ? std::string() : std::string(named.substr(colon + 1))};
        }

        // The channels `topics` name, see topic().
        std::vector<api::ChannelArg> channels(const std::span<const std::string> topics) {
            std::vector<api::ChannelArg> out;
            out.reserve(topics.size());
            for (const std::string_view named: topics) {
                auto [channel, rest] = split(named);
                if (of_a_type(channel)) {
                    out.push_back({.channel = std::move(channel), .inst_type = std::move(rest)});
                } else {
                    out.push_back({.channel = std::move(channel), .inst_id = std::move(rest)});
                }
            }
            return out;
        }

        // The private channels `topics` name, see private_topic().
        std::vector<api::ChannelArg> private_channels(const std::span<const std::string> topics) {
            std::vector<api::ChannelArg> out;
            out.reserve(topics.size());
            for (const std::string_view named: topics) {
                auto [channel, inst_type] = split(named);
                out.push_back({.channel = std::move(channel), .inst_type = std::move(inst_type)});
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

    ws::WSEndpoint private_stream_endpoint(const bool demo) {
        return endpoint(api::PRIVATE_STREAM_PATH, demo);
    }

    std::string private_topic(const std::string_view channel, const std::string_view inst_type) {
        return inst_type.empty() ? std::string(channel) : topic(channel, inst_type);
    }

    StreamProtocol private_stream_protocol(std::function<std::string()> login) {
        StreamProtocol protocol = stream_protocol();
        protocol.subscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::subscribe(private_channels(topics), id); };
        protocol.unsubscribe = [](const std::span<const std::string> topics, const std::string_view id) { return api::unsubscribe(private_channels(topics), id); };
        protocol.login = std::move(login);
        return protocol;
    }
}
