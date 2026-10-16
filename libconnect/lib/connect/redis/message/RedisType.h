#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::redis {
    // The RESP3 type of a node of a reply.
    enum class RedisType: std::uint8_t {
        // Aggregates, whose elements are the nodes that follow, one deeper.
        array,
        push,
        set,
        map,       // its size counts pairs: twice as many elements follow, key then value
        attribute, // data about the reply that follows it, which RedisReplies leaves out

        // Simple values.
        simple_string,
        simple_error,
        number,
        doublean,
        boolean,
        big_number,
        null,
        blob_error,
        verbatim_string, // the value keeps its format prefix, as "txt:"
        blob_string,
        streamed_string,
        streamed_string_part,
    };

    // Its name, for saying what a reply was.
    [[nodiscard]]
    constexpr std::string_view to_string(const RedisType type) noexcept {
        switch (type) {
            case RedisType::array:                return "array";
            case RedisType::push:                 return "push";
            case RedisType::set:                  return "set";
            case RedisType::map:                  return "map";
            case RedisType::attribute:            return "attribute";
            case RedisType::simple_string:        return "simple string";
            case RedisType::simple_error:         return "simple error";
            case RedisType::number:               return "number";
            case RedisType::doublean:             return "double";
            case RedisType::boolean:              return "boolean";
            case RedisType::big_number:           return "big number";
            case RedisType::null:                 return "null";
            case RedisType::blob_error:           return "blob error";
            case RedisType::verbatim_string:      return "verbatim string";
            case RedisType::blob_string:          return "blob string";
            case RedisType::streamed_string:      return "streamed string";
            case RedisType::streamed_string_part: return "streamed string part";
        }
        return "?";
    }

    [[nodiscard]]
    constexpr bool is_aggregate(const RedisType type) noexcept {
        switch (type) {
            case RedisType::array:
            case RedisType::push:
            case RedisType::set:
            case RedisType::map:
            case RedisType::attribute:
                return true;
            default:
                return false;
        }
    }
}
