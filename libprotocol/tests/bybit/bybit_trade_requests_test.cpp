#include <gtest/gtest.h>

#include <chrono>

#include "bybit/Endpoints.h"
#include "bybit/TradeRequests.h"

namespace bybit = scoof::bybit;
using scoof::protocol::Decimal;
using namespace std::chrono_literals;

TEST(BybitTradeRequestsTest, PlaceOrderWritesWhatIsGiven) {
    EXPECT_EQ(bybit::place_order_body({.category = bybit::Category::Linear,
                                       .symbol = "BTCUSDT",
                                       .side = bybit::Side::Sell,
                                       .order_type = bybit::OrderType::Limit,
                                       .qty = Decimal(25, 3),
                                       .price = Decimal(650001, 1),
                                       .time_in_force = bybit::TimeInForce::PostOnly,
                                       .order_link_id = "abc-1",
                                       .reduce_only = true}),
              R"({"category":"linear","symbol":"BTCUSDT","side":"Sell","orderType":"Limit","qty":"0.025","price":"65000.1",)"
              R"("timeInForce":"PostOnly","orderLinkId":"abc-1","reduceOnly":true})");

    // A stop: a market order once the price rises to the trigger; the direction is a number.
    EXPECT_EQ(bybit::place_order_body({.symbol = "BTCUSDT",
                                       .order_type = bybit::OrderType::Market,
                                       .qty = Decimal(1, 3),
                                       .trigger_direction = bybit::TriggerDirection::Rise,
                                       .trigger_price = Decimal(70000, 0)}),
              R"({"category":"linear","symbol":"BTCUSDT","side":"Buy","orderType":"Market","qty":"0.001","triggerDirection":1,"triggerPrice":"70000"})");

    // A spot market buy, sized in the base coin.
    EXPECT_EQ(bybit::place_order_body({.category = bybit::Category::Spot,
                                       .symbol = "BTCUSDT",
                                       .order_type = bybit::OrderType::Market,
                                       .qty = Decimal(15, 4),
                                       .market_unit = bybit::MarketUnit::BaseCoin}),
              R"({"category":"spot","symbol":"BTCUSDT","side":"Buy","orderType":"Market","qty":"0.0015","marketUnit":"baseCoin"})");
}

TEST(BybitTradeRequestsTest, AmendAndCancelNameTheOrderByLinkId) {
    EXPECT_EQ(bybit::amend_order_body({.category = bybit::Category::Inverse, .symbol = "BTCUSD", .order_link_id = "abc1", .qty = Decimal(300, 0),
                                       .trigger_price = Decimal(60000, 0)}),
              R"({"category":"inverse","symbol":"BTCUSD","orderLinkId":"abc1","qty":"300","triggerPrice":"60000"})");
    EXPECT_EQ(bybit::cancel_order_body({.category = bybit::Category::Spot, .symbol = "ETHUSDT", .order_link_id = "abc1"}),
              R"({"category":"spot","symbol":"ETHUSDT","orderLinkId":"abc1"})");
}

TEST(BybitTradeRequestsTest, SignatureCoversTimestampKeyWindowAndPayload) {
    // HMAC-SHA256 under "secret", in hex, as computed apart from this library.
    EXPECT_EQ(bybit::rest_signature("key", "secret", 1658384314791ms, bybit::DEFAULT_RECV_WINDOW,
                                    R"({"category":"linear","symbol":"BTCUSDT","side":"Buy","orderType":"Market","qty":"0.001"})"),
              "aa569ffda49df320dc413e2497b3681853e700f8f8ab2c778cc0c1d25cc73dce");
    // A GET signs its query string.
    EXPECT_EQ(bybit::rest_signature("key", "secret", 1658384314791ms, 5000ms, "category=linear&symbol=BTCUSDT"),
              "ccfb83a4990aaab72c1049cfd1dcf888f713c1fb105568d4526c6ced2f2973d8");
}
