#pragma once

#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "bybit/enums/Category.h"
#include "bybit/enums/KlineInterval.h"

namespace scoof::bybit {
    // Where the WebSocket streams are; connecting to them is up to the caller.
    inline constexpr std::string_view MAINNET_STREAM_HOST = "stream.bybit.com";
    inline constexpr std::string_view TESTNET_STREAM_HOST = "stream-testnet.bybit.com";
    // Demo trading's private stream; its market data is mainnet's.
    inline constexpr std::string_view DEMO_STREAM_HOST = "stream-demo.bybit.com";

    // The path of the public stream of `category`, e.g. "/v5/public/linear".
    [[nodiscard]]
    inline std::string public_stream_path(const Category category) {
        return std::format("/v5/public/{}", to_string(category));
    }

    inline constexpr std::string_view PRIVATE_STREAM_PATH = "/v5/private";

    // Where the REST API is, over HTTPS.
    inline constexpr std::string_view MAINNET_REST_HOST = "api.bybit.com";
    inline constexpr std::string_view TESTNET_REST_HOST = "api-testnet.bybit.com";
    // Demo trading's private requests; its market data is mainnet's.
    inline constexpr std::string_view DEMO_REST_HOST = "api-demo.bybit.com";

    // The trading endpoints, POSTs of the bodies in TradeRequests.h, signed.
    inline constexpr std::string_view CREATE_ORDER_PATH = "/v5/order/create";
    inline constexpr std::string_view AMEND_ORDER_PATH = "/v5/order/amend";
    inline constexpr std::string_view CANCEL_ORDER_PATH = "/v5/order/cancel";

    // The target, path and query, of GET /v5/market/instruments-info for one page of `category`,
    // read by RestParser::instruments(). `cursor` is the previous page's next_page_cursor, empty
    // for the first page; Bybit writes it already URL-encoded, so it goes in as it is. Pages hold
    // the most Bybit allows, 1000; spot does not page and answers with every instrument at once.
    [[nodiscard]]
    inline std::string instruments_info_target(const Category category, const std::string_view cursor = {}) {
        std::string target = std::format("/v5/market/instruments-info?category={}", to_string(category));
        if (category != Category::Spot) {
            target += "&limit=1000";
        }
        if (!cursor.empty()) {
            std::format_to(std::back_inserter(target), "&cursor={}", cursor);
        }
        return target;
    }

    // The target of GET /v5/market/kline: klines of `symbol` at `interval`, newest first, read by
    // RestParser::kline_history(). Spot, linear and inverse only. Without `start` and `end` the
    // latest; `limit` is 1 to 1000, Bybit's default 200. Times in milliseconds since the epoch.
    [[nodiscard]]
    inline std::string kline_target(const Category category, const std::string_view symbol, const KlineInterval interval,
                                    const std::optional<std::chrono::milliseconds> start = std::nullopt,
                                    const std::optional<std::chrono::milliseconds> end = std::nullopt,
                                    const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/v5/market/kline?category={}&symbol={}&interval={}", to_string(category), symbol, to_string(interval));
        if (start) {
            std::format_to(std::back_inserter(target), "&start={}", start->count());
        }
        if (end) {
            std::format_to(std::back_inserter(target), "&end={}", end->count());
        }
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }

    // The target of GET /v5/market/recent-trade: the latest trades of `symbol`, read by
    // RestParser::recent_trades(). `limit` is 1 to 60 for spot, 1 to 1000 for the others;
    // Bybit's default is the most for spot, 500 for the others.
    [[nodiscard]]
    inline std::string recent_trade_target(const Category category, const std::string_view symbol, const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/v5/market/recent-trade?category={}&symbol={}", to_string(category), symbol);
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }

    // The target of GET /v5/market/time, read by RestParser::server_time().
    inline constexpr std::string_view SERVER_TIME_TARGET = "/v5/market/time";
}
