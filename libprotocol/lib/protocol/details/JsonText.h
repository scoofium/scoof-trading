#pragma once

#include <string>
#include <string_view>

namespace scoof::protocol::details {
    // Appends `text` to `out` as a JSON string, quotes included, escaping what JSON requires.
    inline void append_json_string(std::string& out, const std::string_view text) {
        constexpr std::string_view HEX = "0123456789abcdef";
        out.push_back('"');
        for (const char c: text) {
            switch (c) {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        out += "\\u00";
                        out.push_back(HEX[static_cast<unsigned char>(c) >> 4]);
                        out.push_back(HEX[static_cast<unsigned char>(c) & 0xf]);
                    } else {
                        out.push_back(c);
                    }
            }
        }
        out.push_back('"');
    }
}
