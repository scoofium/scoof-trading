#include "connect/redis/stream/RedisStreams.h"

#include <cstddef>
#include <utility>

namespace scoof::redis {
    std::expected<std::vector<RedisStreamEntry>, RedisFailure> range_entries(const RedisReply& reply) {
        if (reply.is_error() || reply.is_null()) {
            return std::unexpected(reply.text().error());
        }
        if (!is_aggregate(reply.type())) {
            return std::unexpected(RedisFailure{.error = errc::unexpected_type});
        }
        std::vector<RedisStreamEntry> entries;
        for (const auto& element: reply.elements()) {
            auto entry = RedisStreamEntry::of(element);
            if (!entry) {
                return std::unexpected(std::move(entry.error()));
            }
            entries.push_back(std::move(*entry));
        }
        return entries;
    }

    std::expected<std::vector<RedisStreamEntry>, RedisFailure> read_entries(const RedisReply& reply, const std::string_view key) {
        if (reply.is_null()) {
            return std::vector<RedisStreamEntry>{};
        }
        if (reply.is_error()) {
            return std::unexpected(reply.text().error());
        }

        const auto elements = reply.elements();
        if (reply.type() == RedisType::map) {
            for (std::size_t i = 0; i + 1 < elements.size(); i += 2) {
                if (elements[i].text() == key) {
                    return range_entries(elements[i + 1]);
                }
            }
            return std::vector<RedisStreamEntry>{};
        }
        if (reply.type() == RedisType::array) {
            for (const auto& stream: elements) {
                const auto pair = stream.elements();
                if (pair.size() == 2 && pair[0].text() == key) {
                    return range_entries(pair[1]);
                }
            }
            return std::vector<RedisStreamEntry>{};
        }
        return std::unexpected(RedisFailure{.error = errc::unexpected_type});
    }
}
