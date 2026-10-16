#include "connect/redis/stream/RedisStreamEntry.h"

#include <utility>

namespace scoof::redis {
    namespace {
        std::unexpected<RedisFailure> unexpected_type() {
            return std::unexpected(RedisFailure{.error = errc::unexpected_type});
        }
    }

    std::expected<RedisStreamEntry, RedisFailure> RedisStreamEntry::of(const RedisReply& reply) {
        if (reply.is_error() || reply.is_null()) {
            return std::unexpected(reply.text().error());
        }
        const auto parts = reply.elements();
        if (parts.size() != 2) {
            return unexpected_type();
        }
        const auto id = parts[0].text();
        if (!id) {
            return std::unexpected(id.error());
        }

        std::vector<std::string_view> fields;
        if (!parts[1].is_null()) {
            const auto values = parts[1].elements();
            if (values.size() % 2 != 0 || (values.empty() && !is_aggregate(parts[1].type()))) {
                return unexpected_type();
            }
            fields.reserve(values.size());
            for (const auto& value: values) {
                const auto text = value.text();
                if (!text) {
                    return std::unexpected(text.error());
                }
                fields.push_back(*text);
            }
        }
        return RedisStreamEntry(*id, std::move(fields));
    }

    std::optional<std::string_view> RedisStreamEntry::find(const std::string_view name) const noexcept {
        for (std::size_t i = 0; i < size(); ++i) {
            if (this->name(i) == name) {
                return value(i);
            }
        }
        return std::nullopt;
    }
}
