// Subscribes on Bybit's real public stream, so it needs internet access; `ctest -LE network`
// skips it. Bybit blocks some regions; the test is skipped there.

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <variant>

#include "adapter/bybit/feed/Streams.h"
#include "adapter/bybit/protocol/parser/WSParser.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/io/IOContext.h"

namespace api = scoof::bybit;
using namespace std::chrono_literals;

TEST(BybitStreamsNetworkTest, SubscribesOnThePublicLinearStream) {
    const scoof::io::IOContext context;
    api::WSParser parser;
    std::optional<api::OpResponse> answer;
    std::optional<api::OrderBookUpdate> book;
    std::optional<scoof::ws::WSCloseInfo> failure;

    scoof::adapter::StreamConnection stream(context, scoof::adapter::bybit::public_stream_endpoint(api::Category::Linear),
        scoof::adapter::bybit::public_stream_protocol(), {
            .on_message = [&](const std::string_view frame) {
                auto message = parser.parse(frame);
                ASSERT_TRUE(message) << frame;
                if (auto* response = std::get_if<api::OpResponse>(&*message)) {
                    answer = *response;
                } else if (auto* update = std::get_if<api::OrderBookUpdate>(&*message)) {
                    book = *update;
                }
                if (answer && book) {
                    context.stop();
                }
            },
            .on_disconnected = [&](const scoof::ws::WSCloseInfo& info, std::chrono::milliseconds) {
                failure = info;
                context.stop();
            },
        });
    stream.subscribe("orderbook.1.BTCUSDT");
    stream.start();
    const scoof::io::Timer deadline = context.after(30s, [&] { context.stop(); });
    context.run();

    if (failure) {
        GTEST_SKIP() << "Bybit's stream is not reachable from here: " << failure->error.message() << " (HTTP " << failure->http_status << ")";
    }
    ASSERT_TRUE(answer) << "no answer to the subscription";
    EXPECT_EQ(answer->op, "subscribe");
    EXPECT_TRUE(answer->success) << answer->ret_msg;
    ASSERT_TRUE(book) << "no order book";
    EXPECT_EQ(book->symbol, "BTCUSDT");
    EXPECT_EQ(book->depth, 1u);
    EXPECT_LE(book->bids.size(), 1u);
}
