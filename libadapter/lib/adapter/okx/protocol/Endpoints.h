#pragma once

#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/okx/protocol/enums/InstType.h"

namespace scoof::okx {
    // Where the WebSocket streams are; connecting to them is up to the caller. The demo
    // (paper trading) streams take the same requests, with demo API keys.
    inline constexpr std::string_view STREAM_HOST = "ws.okx.com";
    inline constexpr std::string_view DEMO_STREAM_HOST = "wspap.okx.com";
    inline constexpr std::string_view STREAM_PORT = "8443";

    // Market data: tickers, trades, order books.
    inline constexpr std::string_view PUBLIC_STREAM_PATH = "/ws/v5/public";
    // Orders, positions and the account, after login.
    inline constexpr std::string_view PRIVATE_STREAM_PATH = "/ws/v5/private";
    // Candles and unmerged trades, among others.
    inline constexpr std::string_view BUSINESS_STREAM_PATH = "/ws/v5/business";

    // Where the REST API is, over HTTPS. The demo uses the same host, with the header
    // "x-simulated-trading: 1".
    inline constexpr std::string_view REST_HOST = "www.okx.com";
    // The header that sends a request to the demo instead, and its value.
    inline constexpr std::string_view DEMO_TRADING_HEADER = "x-simulated-trading";
    inline constexpr std::string_view DEMO_TRADING_VALUE = "1";

    // The trading endpoints, POSTs of the bodies in TradeRequests.h, signed.
    inline constexpr std::string_view PLACE_ORDER_PATH = "/api/v5/trade/order";
    inline constexpr std::string_view AMEND_ORDER_PATH = "/api/v5/trade/amend-order";
    inline constexpr std::string_view CANCEL_ORDER_PATH = "/api/v5/trade/cancel-order";

    // The target, path and query, of GET /api/v5/public/instruments for every instrument of
    // `inst_type`, read by RestParser::instruments(). It does not page.
    [[nodiscard]]
    inline std::string instruments_target(const InstType inst_type) {
        return std::format("/api/v5/public/instruments?instType={}", to_string(inst_type));
    }

    namespace details {
        inline std::string candles_target(const std::string_view path, const std::string_view inst_id, const std::string_view bar,
                                          const std::optional<std::chrono::milliseconds> after, const std::optional<std::chrono::milliseconds> before,
                                          const std::optional<unsigned> limit) {
            std::string target = std::format("{}?instId={}&bar={}", path, inst_id, bar);
            if (after) {
                std::format_to(std::back_inserter(target), "&after={}", after->count());
            }
            if (before) {
                std::format_to(std::back_inserter(target), "&before={}", before->count());
            }
            if (limit) {
                std::format_to(std::back_inserter(target), "&limit={}", *limit);
            }
            return target;
        }
    }

    // The target of GET /api/v5/market/candles: the candles of `inst_id` of `bar`, as for
    // candle_channel(), newest first, read by RestParser::candles(). Only recent ones, about the
    // latest 1440; older ones are history_candles_target()'s.
    //
    // OKX's names read backwards: `after` keeps the candles that started before it (older),
    // `before` those that started after it (newer); both in milliseconds since the epoch.
    // `limit` is at most 300, OKX's default 100.
    [[nodiscard]]
    inline std::string candles_target(const std::string_view inst_id, const std::string_view bar, const std::optional<std::chrono::milliseconds> after = std::nullopt,
                                      const std::optional<std::chrono::milliseconds> before = std::nullopt, const std::optional<unsigned> limit = std::nullopt) {
        return details::candles_target("/api/v5/market/candles", inst_id, bar, after, before, limit);
    }

    // The target of GET /api/v5/market/history-candles: as candles_target(), for candles of
    // recent years. `limit` is at most 100.
    [[nodiscard]]
    inline std::string history_candles_target(const std::string_view inst_id, const std::string_view bar, const std::optional<std::chrono::milliseconds> after = std::nullopt,
                                              const std::optional<std::chrono::milliseconds> before = std::nullopt, const std::optional<unsigned> limit = std::nullopt) {
        return details::candles_target("/api/v5/market/history-candles", inst_id, bar, after, before, limit);
    }

    // The bills' types and sub-types of funding, as OKX numbers them.
    inline constexpr std::string_view FUNDING_BILL_TYPE = "8";
    inline constexpr std::string_view FUNDING_PAID_SUB_TYPE = "173";
    inline constexpr std::string_view FUNDING_RECEIVED_SUB_TYPE = "174";

    // The target of GET /api/v5/account/bills, signed: the account's bills of the last 7 days
    // of `inst_type`'s instruments and of `type`, newest first, read by RestParser::bills().
    // `begin` keeps those at or after it, in milliseconds since the epoch; `after`, a bill id,
    // those older than it, which is how OKX pages. `limit` is at most 100, OKX's default.
    [[nodiscard]]
    inline std::string bills_target(const InstType inst_type, const std::string_view type, const std::optional<std::chrono::milliseconds> begin = std::nullopt,
                                    const std::optional<std::string_view> after = std::nullopt, const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/api/v5/account/bills?instType={}&type={}", to_string(inst_type), type);
        if (begin) {
            std::format_to(std::back_inserter(target), "&begin={}", begin->count());
        }
        if (after) {
            std::format_to(std::back_inserter(target), "&after={}", *after);
        }
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }

    // The target of GET /api/v5/market/trades: the latest trades of `inst_id`, newest first,
    // read by RestParser::trades(). `limit` is at most 500, OKX's default 100.
    [[nodiscard]]
    inline std::string trades_target(const std::string_view inst_id, const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/api/v5/market/trades?instId={}", inst_id);
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }
}
