#pragma once

#include <format>
#include <string>
#include <string_view>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/enums/KlineInterval.h"

namespace scoof::bybit {
    // Public topics, subscribed to on the endpoint of the symbol's category.

    // Depths: 1, 50, 200 or 1000 for spot, linear and inverse; 25 or 100 for options.
    [[nodiscard]]
    inline std::string orderbook_topic(const unsigned depth, const std::string_view symbol) {
        return std::format("orderbook.{}.{}", depth, symbol);
    }

    [[nodiscard]]
    inline std::string public_trade_topic(const std::string_view symbol) {
        return std::format("publicTrade.{}", symbol);
    }

    [[nodiscard]]
    inline std::string ticker_topic(const std::string_view symbol) {
        return std::format("tickers.{}", symbol);
    }

    // Linear and inverse contracts only.
    [[nodiscard]]
    inline std::string liquidation_topic(const std::string_view symbol) {
        return std::format("allLiquidation.{}", symbol);
    }

    [[nodiscard]]
    inline std::string kline_topic(const KlineInterval interval, const std::string_view symbol) {
        return std::format("kline.{}.{}", to_string(interval), symbol);
    }

    // Private topics, subscribed to after auth on the private endpoint. Each covers all
    // categories; private_topic() narrows one to a category, e.g. "order.linear".
    inline constexpr std::string_view ORDER_TOPIC = "order";
    inline constexpr std::string_view EXECUTION_TOPIC = "execution";
    inline constexpr std::string_view EXECUTION_FAST_TOPIC = "execution.fast"; // fewer fields, sooner
    inline constexpr std::string_view POSITION_TOPIC = "position";
    inline constexpr std::string_view WALLET_TOPIC = "wallet";

    [[nodiscard]]
    inline std::string private_topic(const std::string_view topic, const Category category) {
        return std::format("{}.{}", topic, to_string(category));
    }
}
