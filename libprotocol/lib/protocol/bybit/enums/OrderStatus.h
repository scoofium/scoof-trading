#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::bybit {
    using protocol::to_string;

    enum class OrderStatus: std::uint8_t {
        New,
        PartiallyFilled,
        Untriggered,
        Rejected,
        PartiallyFilledCanceled,
        Filled,
        Cancelled,
        Triggered,
        Deactivated
    };

    constexpr auto enum_names(OrderStatus) noexcept {
        return std::to_array<std::string_view>({"New", "PartiallyFilled", "Untriggered", "Rejected", "PartiallyFilledCanceled", "Filled", "Cancelled", "Triggered", "Deactivated"});
    }
}
