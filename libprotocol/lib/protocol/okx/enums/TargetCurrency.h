#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // The currency a spot market order's size is in. OKX sizes a market buy in the quote
    // currency and a market sell in the base one unless told otherwise.
    enum class TargetCurrency: std::uint8_t {
        BaseCcy,
        QuoteCcy
    };

    constexpr auto enum_names(TargetCurrency) noexcept {
        return std::to_array<std::string_view>({"base_ccy", "quote_ccy"});
    }
}
