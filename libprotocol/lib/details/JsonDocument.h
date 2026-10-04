#pragma once

// Internal to the parsers' .cpp files: it brings in simdjson, which the public headers keep out.

#include <optional>
#include <string>
#include <string_view>

#include <simdjson.h>

namespace scoof::protocol::details {
    // simdjson's DOM parser and the padded copy of its input that it needs. Both keep their
    // memory between documents, so that a parser reused for each message seldom allocates.
    class JsonDocument final {
    public:
        // The root of `json` if it is a JSON object, or nothing. Valid until the next parse().
        [[nodiscard]]
        std::optional<simdjson::dom::object> parse(const std::string_view json) {
            // Copied, so that simdjson may read whole blocks past the end of the input.
            _buffer.assign(json);
            _buffer.resize(json.size() + simdjson::SIMDJSON_PADDING);

            simdjson::dom::element document;
            simdjson::dom::object root;
            if (_parser.parse(_buffer.data(), json.size(), false).get(document) != simdjson::SUCCESS
                || document.get_object().get(root) != simdjson::SUCCESS) {
                return std::nullopt;
            }
            return root;
        }

    private:
        simdjson::dom::parser _parser;
        std::string _buffer;
    };
}
