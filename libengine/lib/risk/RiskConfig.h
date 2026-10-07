#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "domain/Currency.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Quantity.h"
#include "risk/TradingState.h"

namespace scoof {
    // The limits on one instrument's orders and position; those not given do not apply. Money
    // is in the instrument's quote currency, price times quantity, which is what spot and linear
    // contracts are worth; it is not for inverse contracts.
    struct RiskLimits final {
        std::optional<Quantity<>> max_order_quantity{};
        std::optional<Money<>> max_order_notional{};
        // What the position could come to on the order's side, if the order and the instrument's
        // other open orders on that side all filled.
        std::optional<Quantity<>> max_position_quantity{};
        std::optional<Money<>> max_position_notional{};
        std::optional<std::size_t> max_open_orders{};
    };

    // At most `count` commands in any `interval`.
    struct RateLimit final {
        std::size_t count = 0;
        std::chrono::milliseconds interval{};
    };

    // The most the realized profit, less commissions, in `currency` may fall to below zero
    // before the risk engine stops trading from adding to positions.
    struct LossLimit final {
        Currency currency;
        Money<> max_loss;
    };

    // What the risk engine holds trading to; see RiskEngine.
    struct RiskConfig final {
        RiskLimits limits{};                                            // of each instrument not in instrument_limits
        std::unordered_map<InstrumentId, RiskLimits> instrument_limits{}; // in place of `limits`, whole
        std::optional<std::size_t> max_open_orders{};                   // of all instruments together
        std::optional<std::uint32_t> max_price_deviation_bps{};         // of a price from the reference one
        std::optional<RateLimit> submit_rate{};
        std::optional<RateLimit> modify_rate{};
        std::vector<LossLimit> loss_limits{};
        TradingState on_loss_limit = TradingState::Reducing; // what a breached loss limit moves trading to
    };
}
