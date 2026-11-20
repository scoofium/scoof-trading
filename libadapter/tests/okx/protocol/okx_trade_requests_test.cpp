#include <gtest/gtest.h>

#include <chrono>

#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/trade/TradeRequests.h"

namespace okx = scoof::okx;
using scoof::protocol::Decimal;
using namespace std::chrono_literals;

TEST(OkxTradeRequestsTest, PlaceOrderWritesWhatIsGiven) {
    EXPECT_EQ(okx::place_order_body({.inst_id = "BTC-USDT-SWAP",
                                     .td_mode = okx::TradeMode::Cross,
                                     .cl_ord_id = "abc1",
                                     .side = okx::Side::Sell,
                                     .ord_type = okx::OrderType::PostOnly,
                                     .size = Decimal(25, 1),
                                     .price = Decimal(650001, 1),
                                     .reduce_only = true}),
              R"({"instId":"BTC-USDT-SWAP","tdMode":"cross","clOrdId":"abc1","side":"sell","ordType":"post_only","sz":"2.5","px":"65000.1","reduceOnly":true})");

    // A spot market buy, sized in the base currency; no price, no client id.
    EXPECT_EQ(okx::place_order_body({.inst_id = "BTC-USDT",
                                     .ord_type = okx::OrderType::Market,
                                     .size = Decimal(1, 3),
                                     .target_currency = okx::TargetCurrency::BaseCcy}),
              R"({"instId":"BTC-USDT","tdMode":"cash","side":"buy","ordType":"market","sz":"0.001","tgtCcy":"base_ccy"})");
}

TEST(OkxTradeRequestsTest, AmendAndCancelNameTheOrderByClientId) {
    EXPECT_EQ(okx::amend_order_body({.inst_id = "BTC-USDT", .cl_ord_id = "abc1", .new_size = Decimal(3, 0), .new_price = Decimal(6400, 0), .req_id = "r1"}),
              R"({"instId":"BTC-USDT","clOrdId":"abc1","newSz":"3","newPx":"6400","reqId":"r1"})");
    EXPECT_EQ(okx::amend_order_body({.inst_id = "BTC-USDT", .cl_ord_id = "abc1", .new_price = Decimal(6400, 0)}),
              R"({"instId":"BTC-USDT","clOrdId":"abc1","newPx":"6400"})");
    EXPECT_EQ(okx::cancel_order_body({.inst_id = "BTC-USDT", .cl_ord_id = "abc1"}), R"({"instId":"BTC-USDT","clOrdId":"abc1"})");
}

TEST(OkxTradeRequestsTest, TimestampIsIsoInUtcToTheMillisecond) {
    EXPECT_EQ(okx::rest_timestamp(1'607'418'537'715ms), "2020-12-08T09:08:57.715Z");
    EXPECT_EQ(okx::rest_timestamp(1'607'418'537'000ms), "2020-12-08T09:08:57.000Z");
}

TEST(OkxTradeRequestsTest, SignatureCoversTimestampMethodPathAndBody) {
    // HMAC-SHA256 under "secret", in base64, as computed apart from this library.
    EXPECT_EQ(okx::rest_signature("secret", "2020-12-08T09:08:57.715Z", "POST", okx::PLACE_ORDER_PATH,
                                  R"({"instId":"BTC-USDT","tdMode":"cash","side":"buy","ordType":"market","sz":"100"})"),
              "+SM6nJSKMKS9+m5bVcez7pXUlsk35EAsSXfA58nI17s=");
    // A GET signs its query, and has no body.
    EXPECT_EQ(okx::rest_signature("secret", "2020-12-08T09:08:57.715Z", "GET", "/api/v5/account/balance?ccy=BTC", ""),
              "wpDvCwYCprcMQsQkxWJiWy+YADoQE4ep+OEKKLimMoY=");
}
