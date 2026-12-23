#pragma once

#include <optional>
#include <string>

#include "adapter/okx/protocol/enums/ContractType.h"
#include "adapter/okx/protocol/enums/InstType.h"
#include "adapter/okx/protocol/enums/InstrumentState.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::okx {
    // One instrument from GET /api/v5/public/instruments. Which fields apply depends on the
    // instrument type; those that do not are absent or empty. Sizes of derivatives are in
    // contracts, each worth contract_value of contract_value_ccy.
    struct InstrumentInfo final {
        InstType inst_type = InstType::Spot;
        std::string inst_id;
        InstrumentState state = InstrumentState::Live;
        std::string base_ccy;    // spot and margin
        std::string quote_ccy;   // spot and margin
        std::string settle_ccy;  // derivatives
        std::string underlying;  // derivatives, e.g. "BTC-USDT"
        std::optional<ContractType> contract_type; // swaps and futures

        // Zero when OKX leaves them empty, as it does for an instrument still "preopen": none
        // the model can make an instrument of.
        protocol::Decimal tick_size{0, 0};
        protocol::Decimal lot_size{0, 0};
        protocol::Decimal min_size{0, 0};
        std::optional<protocol::Decimal> contract_value;      // derivatives
        std::string contract_value_ccy;                       // derivatives
        std::optional<protocol::Decimal> contract_multiplier; // derivatives
        std::optional<protocol::Decimal> max_limit_size;  // of a limit order
        std::optional<protocol::Decimal> max_market_size;  // of a market order
    };
}
