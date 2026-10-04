#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::protocol {
    enum class ParseErrc: std::uint8_t {
        invalid_json,    // not JSON, or not a JSON object
        unknown_message, // neither a push nor the answer to a request
        unknown_topic,   // a push of a topic or channel this library does not read
        missing_field,   // a field the message must have is absent or null
        invalid_field,   // a field of the wrong type, a malformed number, or an unknown name
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const ParseErrc errc) noexcept {
        switch (errc) {
            case ParseErrc::invalid_json:    return "invalid JSON";
            case ParseErrc::unknown_message: return "unknown message";
            case ParseErrc::unknown_topic:   return "unknown topic";
            case ParseErrc::missing_field:   return "missing field";
            case ParseErrc::invalid_field:   return "invalid field";
        }
        return "unknown error";
    }

    struct ParseError final {
        ParseErrc errc = ParseErrc::invalid_json;
        // The field at fault as the exchange names it, e.g. "execPrice"; empty if none is.
        std::string_view field{};

        friend constexpr bool operator==(const ParseError&, const ParseError&) noexcept = default;
    };
}
