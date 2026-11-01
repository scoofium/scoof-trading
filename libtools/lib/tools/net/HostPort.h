#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>
#include <system_error>

namespace scoof {
    // A server's address as a command line gives it: its host, and its port if given, both
    // views into the text read.
    struct HostPort final {
        std::string_view host;
        std::string_view port; // empty when not given
    };

    // "HOST" or "HOST:PORT", or "[ADDRESS]:PORT" for an IPv6 address, which has colons of its
    // own. Nothing for an empty host, or a port that is no number from 1 to 65535.
    [[nodiscard]]
    constexpr std::optional<HostPort> parse_host_port(const std::string_view text) noexcept {
        std::string_view host = text;
        std::string_view port;
        if (text.starts_with('[')) {
            const auto close = text.find(']');
            if (close == std::string_view::npos || (close + 1 != text.size() && text[close + 1] != ':')) {
                return std::nullopt;
            }
            host = text.substr(1, close - 1);
            port = close + 1 == text.size() ? std::string_view() : text.substr(close + 2);
            if (close + 1 != text.size() && port.empty()) {
                return std::nullopt;
            }
        } else if (const auto colon = text.find(':'); colon != std::string_view::npos) {
            host = text.substr(0, colon);
            port = text.substr(colon + 1);
            if (port.empty()) {
                return std::nullopt;
            }
        }
        if (host.empty()) {
            return std::nullopt;
        }
        if (!port.empty()) {
            std::uint32_t number = 0;
            const auto [end, errc] = std::from_chars(port.data(), port.data() + port.size(), number);
            if (errc != std::errc{} || end != port.data() + port.size() || number == 0 || number > 65535) {
                return std::nullopt;
            }
        }
        return HostPort{.host = host, .port = port};
    }
}
