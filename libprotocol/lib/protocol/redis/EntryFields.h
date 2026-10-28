#pragma once

#include <concepts>
#include <cstddef>
#include <string_view>

namespace scoof::redis {
    // The fields of a stream entry, each a name and a value, whatever holds them: libconnect's
    // RedisStreamEntry as read from Redis, or a FieldList over what an encoder wrote. The
    // decoders take either, so that this library needs no Redis client.
    template<typename F>
    concept EntryFields = requires(const F& fields, const std::size_t index) {
        { fields.size() } -> std::convertible_to<std::size_t>;
        { fields.name(index) } -> std::convertible_to<std::string_view>;
        { fields.value(index) } -> std::convertible_to<std::string_view>;
    };
}
