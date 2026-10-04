#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "bybit/Endpoints.h"
#include "bybit/Requests.h"
#include "bybit/Topics.h"
#include "details/Hmac.h"

namespace bybit = scoof::bybit;
using namespace std::chrono_literals;

TEST(BybitTopicsTest, NamesTopicsAsBybitDoes) {
    EXPECT_EQ(bybit::orderbook_topic(50, "BTCUSDT"), "orderbook.50.BTCUSDT");
    EXPECT_EQ(bybit::public_trade_topic("BTCUSDT"), "publicTrade.BTCUSDT");
    EXPECT_EQ(bybit::ticker_topic("BTCUSDT"), "tickers.BTCUSDT");
    EXPECT_EQ(bybit::kline_topic(bybit::KlineInterval::Minute5, "BTCUSDT"), "kline.5.BTCUSDT");
    EXPECT_EQ(bybit::kline_topic(bybit::KlineInterval::Day, "ETHUSDT"), "kline.D.ETHUSDT");
    EXPECT_EQ(bybit::private_topic(bybit::ORDER_TOPIC, bybit::Category::Linear), "order.linear");
}

TEST(BybitEndpointsTest, PublicPathsFollowTheCategory) {
    EXPECT_EQ(bybit::public_stream_path(bybit::Category::Spot), "/v5/public/spot");
    EXPECT_EQ(bybit::public_stream_path(bybit::Category::Option), "/v5/public/option");
}

TEST(BybitEndpointsTest, InstrumentsInfoPagesAllButSpot) {
    EXPECT_EQ(bybit::instruments_info_target(bybit::Category::Linear), "/v5/market/instruments-info?category=linear&limit=1000");
    EXPECT_EQ(bybit::instruments_info_target(bybit::Category::Option, "0%2C2"),
              "/v5/market/instruments-info?category=option&limit=1000&cursor=0%2C2");
    EXPECT_EQ(bybit::instruments_info_target(bybit::Category::Spot), "/v5/market/instruments-info?category=spot");
}

TEST(BybitRequestsTest, SubscribeListsTheTopics) {
    const std::vector<std::string> topics{bybit::orderbook_topic(1, "BTCUSDT"), bybit::public_trade_topic("BTCUSDT")};
    EXPECT_EQ(bybit::subscribe(topics, "req-1"), R"({"req_id":"req-1","op":"subscribe","args":["orderbook.1.BTCUSDT","publicTrade.BTCUSDT"]})");
}

TEST(BybitRequestsTest, UnsubscribeTakesStringViewsWithoutReqId) {
    constexpr std::array<std::string_view, 1> topics{"tickers.ETHUSDT"};
    EXPECT_EQ(bybit::unsubscribe(topics), R"({"op":"unsubscribe","args":["tickers.ETHUSDT"]})");
}

TEST(BybitRequestsTest, PingHasNoArgs) {
    EXPECT_EQ(bybit::ping(), R"({"op":"ping"})");
    EXPECT_EQ(bybit::ping("100001"), R"({"req_id":"100001","op":"ping"})");
}

TEST(BybitRequestsTest, ReqIdIsEscaped) {
    EXPECT_EQ(bybit::ping("a\"b"), R"({"req_id":"a\"b","op":"ping"})");
}

TEST(BybitRequestsTest, AuthSignsGetRealtimeAndTheExpiry) {
    const auto expires = 1662350400000ms;
    const std::string signature = bybit::auth_signature("secret", expires);
    EXPECT_EQ(signature, scoof::protocol::details::hmac_sha256_hex("secret", "GET/realtime1662350400000"));
    EXPECT_EQ(signature.size(), 64u);

    EXPECT_EQ(bybit::auth("key", "secret", expires, "auth-1"),
              R"({"req_id":"auth-1","op":"auth","args":["key",1662350400000,")" + signature + R"("]})");
}
