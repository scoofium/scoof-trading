#pragma once

#include <optional>
#include <string>

#include "adapter/bybit/protocol/enums/ContractType.h"
#include "adapter/bybit/protocol/enums/InstrumentStatus.h"
#include "tools/decimal/FixedValue.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::bybit {
    // One instrument from GET /v5/market/instruments-info. Which fields apply depends on the
    // category; those that do not are absent. Quantities are in the category's unit: the base
    // coin for spot and linear, contracts for options, and USD for inverse.
    struct InstrumentInfo final {
        std::string symbol;
        InstrumentStatus status = InstrumentStatus::Trading;
        std::string base_coin;
        std::string quote_coin;
        std::string settle_coin;                   // empty for spot
        std::optional<ContractType> contract_type; // linear and inverse

        // Prices
        protocol::Decimal tick_size{0, 0};

        // Order sizes
        protocol::Decimal qty_step{0, 0}; // spot's basePrecision
        protocol::Decimal min_order_qty{0, 0};
        protocol::Decimal max_order_qty{0, 0}; // of a limit order
        std::optional<protocol::Decimal> max_market_order_qty; // linear's and inverse's maxMktOrderQty, spot's maxMarketOrderQty
        std::optional<protocol::Decimal> min_notional;         // linear's minNotionalValue, spot's minOrderAmt
    };
}
