#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "domain/InstrumentId.h"
#include "risk/LossLimit.h"
#include "risk/RateLimit.h"
#include "risk/RiskLimits.h"
#include "risk/TradingState.h"

namespace scoof {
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
