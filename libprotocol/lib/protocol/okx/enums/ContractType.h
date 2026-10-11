#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // Linear contracts are margined in the quote currency, inverse ones in the base currency.
    enum class ContractType: std::uint8_t {
        Linear,
        Inverse
    };

    constexpr auto enum_names(ContractType) noexcept {
        return std::to_array<std::string_view>({"linear", "inverse"});
    }
}
