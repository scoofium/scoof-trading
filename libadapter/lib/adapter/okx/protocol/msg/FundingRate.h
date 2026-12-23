#pragma once

#include <chrono>
#include <optional>
#include <string>

#include "adapter/okx/protocol/msg/Push.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // A perpetual swap's funding, from channel "funding-rate", which OKX pushes every 30 to 90
    // seconds, changed or not. The rate is of the current period, charged at `funding_time`;
    // OKX gives it to 16 decimals, rounded here if it has more digits than a Decimal holds.
    // The rate is absent where OKX leaves it empty.
    struct FundingRate final {
        std::optional<protocol::Decimal> funding_rate;
        std::chrono::milliseconds funding_time{};
        std::string inst_id;
        std::chrono::milliseconds ts{};
    };

    using FundingRateUpdate = Push<FundingRate>;
}
