#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    enum class OrderType: std::uint8_t {
        Market,
        Limit,
        PostOnly,
        Fok,
        Ioc,
        OptimalLimitIoc,
        Mmp,
        MmpAndPostOnly,
        OpFok
    };

    constexpr auto enum_names(OrderType) noexcept {
        return std::to_array<std::string_view>({"market", "limit", "post_only", "fok", "ioc", "optimal_limit_ioc", "mmp", "mmp_and_post_only", "op_fok"});
    }
}
