#pragma once

#include <chrono>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/binance/protocol/enums/KlineInterval.h"

namespace scoof::binance {
    // Binance's USDⓈ-M futures API: its contracts settled in USDT, USDC and the like. Spot and
    // COIN-M futures are APIs of their own, on other hosts.

    // Where the WebSocket streams are; connecting to them is up to the caller. The testnet's
    // hosts are named "demo-", as Binance's docs name them.
    inline constexpr std::string_view MAINNET_STREAM_HOST = "fstream.binance.com";
    inline constexpr std::string_view TESTNET_STREAM_HOST = "demo-fstream.binance.com";

    // The routes the streams are split into. The public one carries the books, as their best
    // levels ("@bookTicker") and their changes ("@depth"); the market one the rest of the
    // market data: trades, mark prices, klines and liquidations. Each takes its streams in
    // SUBSCRIBE frames, its pushes unwrapped.
    inline constexpr std::string_view PUBLIC_STREAM_PATH = "/public/ws";
    inline constexpr std::string_view MARKET_STREAM_PATH = "/market/ws";

    // The path of the user data stream of `listen_key`, which POST /fapi/v1/listenKey hands
    // out: the account's orders, fills, balances and positions.
    [[nodiscard]]
    inline std::string private_stream_path(const std::string_view listen_key) {
        return std::format("/private/ws/{}", listen_key);
    }

    // Where the REST API is, over HTTPS.
    inline constexpr std::string_view MAINNET_REST_HOST = "fapi.binance.com";
    inline constexpr std::string_view TESTNET_REST_HOST = "demo-fapi.binance.com";

    // Market data, GETs, each read by RestParser.

    // GET /fapi/v1/exchangeInfo: every contract, at once; weight 1.
    inline constexpr std::string_view EXCHANGE_INFO_TARGET = "/fapi/v1/exchangeInfo";

    // GET /fapi/v1/time.
    inline constexpr std::string_view SERVER_TIME_TARGET = "/fapi/v1/time";

    // The depths of book GET /fapi/v1/depth serves.
    [[nodiscard]]
    constexpr bool depth_limit_served(const unsigned limit) noexcept {
        return limit == 5 || limit == 10 || limit == 20 || limit == 50 || limit == 100 || limit == 500 || limit == 1000;
    }

    // GET /fapi/v1/depth: the book of `symbol`, to `limit` levels a side, one of those
    // depth_limit_served() takes; of weight 2 to 20, the deeper the more.
    [[nodiscard]]
    inline std::string depth_target(const std::string_view symbol, const unsigned limit) {
        return std::format("/fapi/v1/depth?symbol={}&limit={}", symbol, limit);
    }

    // The most klines GET /fapi/v1/klines answers with.
    inline constexpr unsigned MAX_KLINES = 1500;

    // GET /fapi/v1/klines: those of `symbol` at `interval` opening from `start` to `end`, both
    // inclusive, oldest first; without them the latest. `limit` is 1 to MAX_KLINES, Binance's
    // default 500. Times in milliseconds since the epoch.
    [[nodiscard]]
    inline std::string klines_target(const std::string_view symbol, const KlineInterval interval,
                                     const std::optional<std::chrono::milliseconds> start = std::nullopt,
                                     const std::optional<std::chrono::milliseconds> end = std::nullopt,
                                     const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/fapi/v1/klines?symbol={}&interval={}", symbol, to_string(interval));
        if (start) {
            std::format_to(std::back_inserter(target), "&startTime={}", start->count());
        }
        if (end) {
            std::format_to(std::back_inserter(target), "&endTime={}", end->count());
        }
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }

    // The most trades GET /fapi/v1/aggTrades answers with.
    inline constexpr unsigned MAX_AGG_TRADES = 1000;

    // GET /fapi/v1/aggTrades: the trades of `symbol`, oldest first; from `start` to `end`, which
    // may be at most an hour apart, or the latest. `limit` is 1 to MAX_AGG_TRADES, Binance's
    // default 500.
    [[nodiscard]]
    inline std::string agg_trades_target(const std::string_view symbol, const std::optional<std::chrono::milliseconds> start = std::nullopt,
                                         const std::optional<std::chrono::milliseconds> end = std::nullopt,
                                         const std::optional<unsigned> limit = std::nullopt) {
        std::string target = std::format("/fapi/v1/aggTrades?symbol={}", symbol);
        if (start) {
            std::format_to(std::back_inserter(target), "&startTime={}", start->count());
        }
        if (end) {
            std::format_to(std::back_inserter(target), "&endTime={}", end->count());
        }
        if (limit) {
            std::format_to(std::back_inserter(target), "&limit={}", *limit);
        }
        return target;
    }

    // The account's endpoints, each a path the signed request adds its parameters to, see
    // signed_query(): TradeRequests.h's for the trading ones.

    // POST, PUT and DELETE: the user data stream's key, made, kept alive, or closed. They need
    // the API key, and no signature.
    inline constexpr std::string_view LISTEN_KEY_PATH = "/fapi/v1/listenKey";

    // POST to place, PUT to modify, DELETE to cancel and GET to query one order.
    inline constexpr std::string_view ORDER_PATH = "/fapi/v1/order";
    // GET: every open order, of weight 40 without a symbol.
    inline constexpr std::string_view OPEN_ORDERS_PATH = "/fapi/v1/openOrders";
    // GET: the positions open, or with open orders.
    inline constexpr std::string_view POSITION_RISK_PATH = "/fapi/v3/positionRisk";
    // GET: the balance of each asset.
    inline constexpr std::string_view BALANCE_PATH = "/fapi/v3/balance";
    // GET: the account's profit and loss, as funding, by the parameters income_query() makes.
    inline constexpr std::string_view INCOME_PATH = "/fapi/v1/income";
    // GET: the fills of an order, by the parameters user_trades_query() makes.
    inline constexpr std::string_view USER_TRADES_PATH = "/fapi/v1/userTrades";
    // GET: whether the account is in hedge mode.
    inline constexpr std::string_view POSITION_MODE_PATH = "/fapi/v1/positionSide/dual";

    // The income type of the funding a position paid or was paid.
    inline constexpr std::string_view FUNDING_FEE = "FUNDING_FEE";

    // The most entries GET /fapi/v1/income answers with.
    inline constexpr unsigned MAX_INCOMES = 1000;

    // The parameters of GET /fapi/v1/income of `income_type`, from `start`, the most it allows.
    [[nodiscard]]
    inline std::string income_query(const std::string_view income_type, const std::chrono::milliseconds start) {
        return std::format("incomeType={}&startTime={}&limit={}", income_type, start.count(), MAX_INCOMES);
    }

    // The most fills GET /fapi/v1/userTrades answers with.
    inline constexpr unsigned MAX_USER_TRADES = 1000;

    // The parameters of GET /fapi/v1/userTrades of the order `order_id` of `symbol`, the most it
    // allows: more fills than that of one order are not looked for.
    [[nodiscard]]
    inline std::string user_trades_query(const std::string_view symbol, const std::uint64_t order_id) {
        return std::format("symbol={}&orderId={}&limit={}", symbol, order_id, MAX_USER_TRADES);
    }
}
