#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "bybit/enums/Category.h"
#include "bybit/enums/ContractType.h"
#include "bybit/enums/InstrumentStatus.h"
#include "bybit/enums/OptionType.h"
#include "common/DecimalText.h"
#include "decimal/FixedValue.h"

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
        std::optional<OptionType> option_type;     // options

        // Prices
        protocol::Decimal tick_size{0, 0};
        std::optional<protocol::Decimal> min_price; // derivatives
        std::optional<protocol::Decimal> max_price;
        std::optional<FixedPrecision> price_scale;  // linear and inverse: the decimal places of a price

        // Order sizes
        protocol::Decimal qty_step{0, 0}; // spot's basePrecision
        protocol::Decimal min_order_qty{0, 0};
        protocol::Decimal max_order_qty{0, 0}; // of a limit order
        std::optional<protocol::Decimal> max_market_order_qty; // linear and inverse
        std::optional<protocol::Decimal> min_notional;         // linear's minNotionalValue, spot's minOrderAmt
        std::optional<protocol::Decimal> max_notional;         // spot's maxOrderAmt

        // Leverage, for linear and inverse
        std::optional<protocol::Decimal> min_leverage;
        std::optional<protocol::Decimal> max_leverage;
        std::optional<protocol::Decimal> leverage_step;

        // Derivatives
        std::optional<std::chrono::milliseconds> launch_time;
        std::optional<std::chrono::milliseconds> delivery_time; // absent for perpetuals
        std::optional<protocol::Decimal> delivery_fee_rate;
        std::optional<std::chrono::minutes> funding_interval;   // perpetuals
        std::optional<protocol::Decimal> upper_funding_rate;
        std::optional<protocol::Decimal> lower_funding_rate;
    };

    // One page of instruments. Spot answers with all of them at once; the other categories page,
    // and the next page is requested with next_page_cursor, see instruments_info_target().
    struct InstrumentsPage final {
        Category category = Category::Linear;
        std::vector<InstrumentInfo> instruments;
        std::string next_page_cursor; // empty on the last page
    };
}
