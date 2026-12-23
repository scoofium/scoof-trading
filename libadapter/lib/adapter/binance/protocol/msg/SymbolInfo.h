#pragma once

#include <optional>
#include <string>

#include "adapter/binance/protocol/enums/ContractStatus.h"
#include "adapter/binance/protocol/enums/ContractType.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::binance {
    // A contract of GET /fapi/v1/exchangeInfo, with what its filters say. Its type and status
    // are nothing when Binance names one the parser does not know, as it adds them without
    // notice, so that one contract does not fail the whole list.
    struct SymbolInfo final {
        std::string symbol; // "BTCUSDT", or "BTCUSDT_261225" for a future of that delivery
        std::optional<ContractType> contract_type{};
        std::optional<ContractStatus> status{};
        std::string base_asset;
        std::string quote_asset;
        std::string margin_asset;

        // PRICE_FILTER
        protocol::Decimal tick_size{0, 0};
        // LOT_SIZE, of a limit order
        protocol::Decimal step_size{0, 0};
        protocol::Decimal min_quantity{0, 0};
        protocol::Decimal max_quantity{0, 0};
        // MARKET_LOT_SIZE
        std::optional<protocol::Decimal> max_market_quantity{};
        // MIN_NOTIONAL: what an order's price times its quantity must come to, unless it only
        // reduces a position.
        std::optional<protocol::Decimal> min_notional{};
    };
}
