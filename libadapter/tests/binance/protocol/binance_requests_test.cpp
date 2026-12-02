#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>
#include <string_view>

#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/Requests.h"
#include "adapter/binance/protocol/StreamNames.h"
#include "adapter/binance/protocol/trade/TradeRequests.h"

namespace {
    namespace binance = scoof::binance;
    using namespace std::chrono_literals;
    using scoof::protocol::Decimal;
}

TEST(BinanceRequestsTest, SubscribeAndUnsubscribe) {
    const std::array<std::string, 2> streams{"btcusdt@aggTrade", "ethusdt@markPrice@1s"};
    EXPECT_EQ(binance::subscribe(streams, 1), R"({"method":"SUBSCRIBE","params":["btcusdt@aggTrade","ethusdt@markPrice@1s"],"id":1})");
    EXPECT_EQ(binance::unsubscribe(std::array<std::string_view, 1>{"btcusdt@depth@100ms"}, 312),
              R"({"method":"UNSUBSCRIBE","params":["btcusdt@depth@100ms"],"id":312})");
}

TEST(BinanceRequestsTest, StreamNamesAreInLowerCase) {
    EXPECT_EQ(binance::book_ticker_stream("BTCUSDT"), "btcusdt@bookTicker");
    EXPECT_EQ(binance::depth_stream("BTCUSDT"), "btcusdt@depth@100ms");
    EXPECT_EQ(binance::agg_trade_stream("1000PEPEUSDT"), "1000pepeusdt@aggTrade");
    EXPECT_EQ(binance::mark_price_stream("BTCUSDT"), "btcusdt@markPrice@1s");
    EXPECT_EQ(binance::force_order_stream("BTCUSDT_261225"), "btcusdt_261225@forceOrder");
    EXPECT_EQ(binance::kline_stream("BTCUSDT", binance::KlineInterval::Month1), "btcusdt@kline_1M");
}

TEST(BinanceRequestsTest, RestTargets) {
    EXPECT_EQ(binance::depth_target("BTCUSDT", 1000), "/fapi/v1/depth?symbol=BTCUSDT&limit=1000");
    EXPECT_TRUE(binance::depth_limit_served(1000));
    EXPECT_FALSE(binance::depth_limit_served(7));
    EXPECT_EQ(binance::klines_target("BTCUSDT", binance::KlineInterval::Hour4, 1000ms, 2000ms, 1500),
              "/fapi/v1/klines?symbol=BTCUSDT&interval=4h&startTime=1000&endTime=2000&limit=1500");
    EXPECT_EQ(binance::klines_target("BTCUSDT", binance::KlineInterval::Minute1), "/fapi/v1/klines?symbol=BTCUSDT&interval=1m");
    EXPECT_EQ(binance::agg_trades_target("BTCUSDT", 1000ms, std::nullopt, 1000), "/fapi/v1/aggTrades?symbol=BTCUSDT&startTime=1000&limit=1000");
    EXPECT_EQ(binance::private_stream_path("abc"), "/private/ws/abc");
    EXPECT_EQ(binance::income_query("FUNDING_FEE", 5ms), "incomeType=FUNDING_FEE&startTime=5&limit=1000");
}

TEST(BinanceRequestsTest, PlaceOrder) {
    EXPECT_EQ(binance::place_order_query({.symbol = "BTCUSDT", .side = binance::Side::Buy, .type = binance::OrderType::Limit,
                                          .quantity = Decimal(1, 3), .price = Decimal(5000000, 2),
                                          .time_in_force = binance::TimeInForce::Gtx, .new_client_order_id = "scoof-1"}),
              "symbol=BTCUSDT&side=BUY&type=LIMIT&timeInForce=GTX&quantity=0.001&price=50000.00&newClientOrderId=scoof-1");
    EXPECT_EQ(binance::place_order_query({.symbol = "BTCUSDT", .side = binance::Side::Sell, .type = binance::OrderType::StopMarket,
                                          .quantity = Decimal(2, 0), .stop_price = Decimal(49000, 0), .reduce_only = true}),
              "symbol=BTCUSDT&side=SELL&type=STOP_MARKET&quantity=2&stopPrice=49000&reduceOnly=true");
}

TEST(BinanceRequestsTest, ModifyCancelAndLookUp) {
    EXPECT_EQ(binance::modify_order_query({.symbol = "BTCUSDT", .orig_client_order_id = "scoof-1", .side = binance::Side::Sell,
                                           .quantity = Decimal(5, 3), .price = Decimal(51000, 0)}),
              "symbol=BTCUSDT&origClientOrderId=scoof-1&side=SELL&quantity=0.005&price=51000");
    EXPECT_EQ(binance::order_query({.symbol = "BTCUSDT", .orig_client_order_id = "scoof-1"}), "symbol=BTCUSDT&origClientOrderId=scoof-1");
    EXPECT_EQ(binance::order_query({.symbol = "BTCUSDT", .order_id = 42}), "symbol=BTCUSDT&orderId=42");
}

TEST(BinanceRequestsTest, SignedQuery) {
    // The secret of Binance's own example; the signature as Python's hmac makes it.
    constexpr std::string_view SECRET = "NhqPtmdSJYdKjVHjA7PZj4Mge3R5YNiP1e3UZjInClVN65XAbvqqM6A7H5fATj0j";
    EXPECT_EQ(binance::signed_query("symbol=BTCUSDT&side=BUY&type=LIMIT&timeInForce=GTC&quantity=1&price=0.1", SECRET, 1499827319559ms),
              "symbol=BTCUSDT&side=BUY&type=LIMIT&timeInForce=GTC&quantity=1&price=0.1&timestamp=1499827319559&recvWindow=5000"
              "&signature=f48df38d87ed9b8082e7e428f9a9922053743cd6674967686ef85b1cc7ba4291");
    // Of a request with no parameters of its own.
    EXPECT_TRUE(binance::signed_query("", SECRET, 1ms, 10000ms).starts_with("timestamp=1&recvWindow=10000&signature="));
}
