#pragma once

#include <array>
#include <cassert>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "adapter/common/protocol/details/JsonText.h"

namespace scoof::protocol::details {
    // Writes JSON into a string, placing the commas and escaping the strings: for the requests
    // exchanges take. Members are written as key() then a value; values in an array directly.
    //
    //     JsonWriter json;
    //     json.begin_object().member("op", "subscribe").key("args").begin_array().string("a").end_array().end_object();
    //     std::move(json).take(); // {"op":"subscribe","args":["a"]}
    class JsonWriter final {
    public:
        JsonWriter& begin_object() {
            open('{');
            return *this;
        }

        JsonWriter& end_object() {
            close('}');
            return *this;
        }

        JsonWriter& begin_array() {
            open('[');
            return *this;
        }

        JsonWriter& end_array() {
            close(']');
            return *this;
        }

        // The key of the member whose value is written next.
        JsonWriter& key(const std::string_view name) {
            separate();
            append_json_string(_out, name);
            _out.push_back(':');
            _after_key = true;
            return *this;
        }

        JsonWriter& string(const std::string_view value) {
            separate();
            append_json_string(_out, value);
            return *this;
        }

        JsonWriter& number(const std::int64_t value) {
            separate();
            char digits[24];
            _out.append(digits, std::to_chars(digits, digits + sizeof(digits), value).ptr);
            return *this;
        }

        JsonWriter& boolean(const bool value) {
            separate();
            _out.append(value ? "true" : "false");
            return *this;
        }

        // "name":"value".
        JsonWriter& member(const std::string_view name, const std::string_view value) {
            return key(name).string(value);
        }

        // "name":"value", or nothing when `value` is empty, as for an optional request id.
        JsonWriter& member_unless_empty(const std::string_view name, const std::string_view value) {
            return value.empty() ? *this : member(name, value);
        }

        // The JSON written; every object and array must be closed.
        [[nodiscard]]
        std::string take() && {
            assert(_depth == 0 && "JSON taken with an object or array left open");
            return std::move(_out);
        }

    private:
        static constexpr std::size_t MAX_DEPTH = 8;

        // Writes the comma before a value or key, unless it is the first in its object or
        // array, or the value of the key just written.
        void separate() {
            if (_after_key) {
                _after_key = false;
                return;
            }
            if (_depth != 0) {
                if (!_first[_depth - 1]) {
                    _out.push_back(',');
                }
                _first[_depth - 1] = false;
            }
        }

        void open(const char bracket) {
            assert(_depth < MAX_DEPTH && "JSON nested too deep");
            separate();
            _out.push_back(bracket);
            _first[_depth++] = true;
        }

        void close(const char bracket) {
            assert(_depth != 0 && !_after_key && "JSON closed without an open object or array, or after a key");
            _out.push_back(bracket);
            --_depth;
        }

        std::string _out;
        std::array<bool, MAX_DEPTH> _first{}; // per open object or array: nothing written in it yet
        std::size_t _depth{0};
        bool _after_key{false};
    };
}
