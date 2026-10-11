#pragma once

#include <string_view>

#include "protocol/common/ParseErrc.h"

namespace scoof::protocol {
    struct ParseError final {
        ParseErrc errc = ParseErrc::invalid_json;
        // The field at fault as the exchange names it, e.g. "execPrice"; empty if none is.
        std::string_view field{};

        friend constexpr bool operator==(const ParseError&, const ParseError&) noexcept = default;
    };
}
