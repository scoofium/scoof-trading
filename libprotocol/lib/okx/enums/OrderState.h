#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace scoof::okx {
    enum class OrderState: std::uint8_t {
        Live,
        PartiallyFilled,
        Filled,
        Canceled,
        MmpCanceled
    };

    constexpr auto enum_names(OrderState) noexcept {
        return std::to_array<std::string_view>({"live", "partially_filled", "filled", "canceled", "mmp_canceled"});
    }
}
