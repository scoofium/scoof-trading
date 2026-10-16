#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

#include "connect/redis/error/RedisFailure.h"
#include "connect/redis/message/RedisNode.h"
#include "connect/redis/message/RedisType.h"

namespace scoof::redis {
    // The reply to one command: a view of its nodes, depth first, in the RedisReplies it came
    // in, which must outlive it.
    //
    // The accessors give the value of a reply of the type that holds it, and a failure for any
    // other: errc::server_error, with the server's text, for an error; errc::null_reply for
    // null; errc::unexpected_type otherwise. Redis sends many numbers as strings (GET of a
    // counter, INCRBYFLOAT), so integer() and real() read strings too.
    class RedisReply final {
    public:
        // `nodes` is a whole reply: its first node at the lowest depth, then that one's
        // elements. Never empty.
        explicit RedisReply(std::span<const RedisNode> nodes) noexcept:
            _nodes(nodes) {}

        // The node the reply starts with.
        [[nodiscard]]
        const RedisNode& root() const noexcept {
            return _nodes.front();
        }

        [[nodiscard]]
        RedisType type() const noexcept {
            return root().type;
        }

        // Its nodes, depth first.
        [[nodiscard]]
        std::span<const RedisNode> nodes() const noexcept {
            return _nodes;
        }

        // A simple or blob error; text() is then its failure, whose detail is the error's text.
        [[nodiscard]]
        bool is_error() const noexcept {
            return type() == RedisType::simple_error || type() == RedisType::blob_error;
        }

        [[nodiscard]]
        bool is_null() const noexcept {
            return type() == RedisType::null;
        }

        // A simple, blob or verbatim string, as it came: a verbatim one keeps its format prefix.
        [[nodiscard]]
        std::expected<std::string_view, RedisFailure> text() const;

        // A number, or a string holding a whole number.
        [[nodiscard]]
        std::expected<std::int64_t, RedisFailure> integer() const;

        // A double or a number, or a string holding one, "inf" and "nan" included.
        [[nodiscard]]
        std::expected<double, RedisFailure> real() const;

        // A boolean, or a number, true unless 0, as the commands that predate RESP3 answer.
        [[nodiscard]]
        std::expected<bool, RedisFailure> boolean() const;

        // The elements of an aggregate, each a reply of its own: of a map, its keys and values
        // one after the other. Empty for a simple value.
        [[nodiscard]]
        std::vector<RedisReply> elements() const;

    private:
        // The failure a reply that is not of the type asked for is.
        [[nodiscard]]
        RedisFailure mismatch() const;

        std::span<const RedisNode> _nodes;
    };
}
