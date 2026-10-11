#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "adapter/bybit/feed/Streams.h"

namespace api = scoof::bybit;
using scoof::adapter::bybit::Environment;
using scoof::adapter::bybit::market_rest_host;
using scoof::adapter::bybit::private_stream_endpoint;
using scoof::adapter::bybit::public_stream_endpoint;
using scoof::adapter::bybit::rest_host;
using scoof::adapter::bybit::public_stream_protocol;

TEST(BybitStreamsTest, PublicEndpointsFollowTheCategory) {
    const auto linear = public_stream_endpoint(api::Category::Linear);
    EXPECT_EQ(linear.host, "stream.bybit.com");
    EXPECT_EQ(linear.port, "443");
    EXPECT_EQ(linear.target, "/v5/public/linear");
    EXPECT_EQ(public_stream_endpoint(api::Category::Spot, Environment::testnet).host, "stream-testnet.bybit.com");
    // Demo trading's market data is mainnet's; only its private stream is its own.
    EXPECT_EQ(public_stream_endpoint(api::Category::Spot, Environment::demo).host, "stream.bybit.com");
    EXPECT_EQ(private_stream_endpoint(Environment::demo).host, "stream-demo.bybit.com");
    EXPECT_EQ(private_stream_endpoint(Environment::demo).target, "/v5/private");
    EXPECT_EQ(private_stream_endpoint(Environment::testnet).host, "stream-testnet.bybit.com");
    EXPECT_EQ(rest_host(Environment::demo), "api-demo.bybit.com");
    EXPECT_EQ(market_rest_host(Environment::demo), "api.bybit.com");
    EXPECT_EQ(market_rest_host(Environment::testnet), "api-testnet.bybit.com");
}

TEST(BybitStreamsTest, PublicProtocolWritesBybitsFrames) {
    const auto protocol = public_stream_protocol();
    const std::vector<std::string> topics{"orderbook.1.BTCUSDT", "publicTrade.BTCUSDT"};
    EXPECT_EQ(protocol.subscribe(topics, "7"), R"({"req_id":"7","op":"subscribe","args":["orderbook.1.BTCUSDT","publicTrade.BTCUSDT"]})");
    EXPECT_EQ(protocol.unsubscribe(topics, {}), R"({"op":"unsubscribe","args":["orderbook.1.BTCUSDT","publicTrade.BTCUSDT"]})");
    EXPECT_EQ(protocol.ping, R"({"op":"ping"})");
    EXPECT_EQ(protocol.max_topics_per_frame, 10u);
    EXPECT_FALSE(protocol.login);
}
