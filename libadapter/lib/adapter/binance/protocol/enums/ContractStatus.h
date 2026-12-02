#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "tools/protocol/NamedEnum.h"

namespace scoof::binance {
    using protocol::to_string;

    // Whether a contract trades. SETTLING is one being delisted, CLOSE one gone.
    enum class ContractStatus: std::uint8_t {
        PendingTrading,
        Trading,
        PreDelivering,
        Delivering,
        Delivered,
        PreSettle,
        Settling,
        Close,
        TradingHalt,
        TradingCancelOnly
    };

    constexpr auto enum_names(ContractStatus) noexcept {
        return std::to_array<std::string_view>({"PENDING_TRADING", "TRADING", "PRE_DELIVERING", "DELIVERING", "DELIVERED", "PRE_SETTLE", "SETTLING", "CLOSE", "TRADING_HALT", "TRADING_CANCEL_ONLY"});
    }
}
