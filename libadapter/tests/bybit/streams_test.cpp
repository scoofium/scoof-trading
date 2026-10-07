#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "bybit/Streams.h"

namespace api = scoof::bybit;
using scoof::adapter::bybit::public_stream_endpoint;
using scoof::adapter::bybit::public_stream_protocol;

TEST(BybitStreamsTest, PublicEndpointsFollowTheCategory) {
    const auto linear = public_stream_endpoint(api::Category::Linear);
    EXPECT_EQ(linear.host, "stream.bybit.com");
    EXPECT_EQ(linear.port, "443");
    EXPECT_EQ(linear.target, "/v5/public/linear");
    EXPECT_EQ(public_stream_endpoint(api::Category::Spot, true).host, "stream-testnet.bybit.com");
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
