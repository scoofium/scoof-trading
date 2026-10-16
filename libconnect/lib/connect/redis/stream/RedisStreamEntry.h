#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/message/RedisReply.h"

namespace scoof::redis {
    // One entry of a stream: its ID and its fields, each a name and a value. It views the
    // RedisReplies it was read from, which must outlive it.
    class RedisStreamEntry final {
    public:
        // The entry of a reply of XRANGE, XREVRANGE or XREAD: [id, [name, value, ...]]. The
        // fields of an entry deleted since, which XREADGROUP gives as null, are none.
        [[nodiscard]]
        static std::expected<RedisStreamEntry, RedisFailure> of(const RedisReply& reply);

        // "<milliseconds>-<sequence>", which orders the entries of a stream.
        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id;
        }

        // The number of fields.
        [[nodiscard]]
        std::size_t size() const noexcept {
            return _fields.size() / 2;
        }

        [[nodiscard]]
        std::string_view name(const std::size_t index) const noexcept {
            return _fields[2 * index];
        }

        [[nodiscard]]
        std::string_view value(const std::size_t index) const noexcept {
            return _fields[2 * index + 1];
        }

        // The value of the first field of that name, if there is one.
        [[nodiscard]]
        std::optional<std::string_view> find(std::string_view name) const noexcept;

    private:
        RedisStreamEntry(const std::string_view id, std::vector<std::string_view> fields) noexcept:
            _id(id),
            _fields(std::move(fields)) {}

        std::string_view _id;
        std::vector<std::string_view> _fields; // names and values, one after the other
    };
}
