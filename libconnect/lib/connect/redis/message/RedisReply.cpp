#include "connect/redis/message/RedisReply.h"

#include <charconv>
#include <string>
#include <system_error>

namespace scoof::redis {
    namespace {
        // The whole of `text` as a number of type T.
        template<typename T>
        [[nodiscard]]
        std::expected<T, RedisFailure> parse(const std::string_view text) {
            if (text.empty()) {
                return std::unexpected(RedisFailure{.error = errc::not_a_number});
            }
            T value{};
            const char* end = text.data() + text.size();
            const auto [ptr, ec] = std::from_chars(text.data(), end, value);
            if (ec != std::errc{} || ptr != end) {
                return std::unexpected(RedisFailure{.error = errc::not_a_number});
            }
            return value;
        }

        bool is_string(const RedisType type) noexcept {
            return type == RedisType::simple_string || type == RedisType::blob_string || type == RedisType::verbatim_string;
        }
    }

    RedisFailure RedisReply::mismatch() const {
        if (is_error()) {
            return {.error = errc::server_error, .detail = std::string(root().value)};
        }
        if (is_null()) {
            return {.error = errc::null_reply};
        }
        return {.error = errc::unexpected_type};
    }

    std::expected<std::string_view, RedisFailure> RedisReply::text() const {
        if (!is_string(type())) {
            return std::unexpected(mismatch());
        }
        return root().value;
    }

    std::expected<std::int64_t, RedisFailure> RedisReply::integer() const {
        if (type() != RedisType::number && !is_string(type())) {
            return std::unexpected(mismatch());
        }
        return parse<std::int64_t>(root().value);
    }

    std::expected<double, RedisFailure> RedisReply::real() const {
        if (type() != RedisType::doublean && type() != RedisType::number && !is_string(type())) {
            return std::unexpected(mismatch());
        }
        return parse<double>(root().value);
    }

    std::expected<bool, RedisFailure> RedisReply::boolean() const {
        if (type() == RedisType::boolean) {
            return root().value == "t";
        }
        if (type() == RedisType::number) {
            return parse<std::int64_t>(root().value).transform([](const std::int64_t value) { return value != 0; });
        }
        return std::unexpected(mismatch());
    }

    std::vector<RedisReply> RedisReply::elements() const {
        std::vector<RedisReply> result;
        if (!is_aggregate(type())) {
            return result;
        }
        result.reserve(type() == RedisType::map || type() == RedisType::attribute ? 2 * root().size : root().size);

        // Each element runs from a node one deeper than the root to the next node as shallow.
        const std::size_t depth = root().depth + 1;
        std::size_t start = 1;
        while (start < _nodes.size()) {
            std::size_t end = start + 1;
            while (end < _nodes.size() && _nodes[end].depth > depth) {
                ++end;
            }
            result.emplace_back(_nodes.subspan(start, end - start));
            start = end;
        }
        return result;
    }
}
