// Integration tests for WSClient against Binance's public market data streams.
// They need internet access; `ctest -LE network` leaves them out.

#include <atomic>
#include <charconv>
#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "ws/WSClient.h"
#include "ws_test_utils.h"
#include "ws/WSError.h"

namespace {
    using scoof::ws::WSEndpoint;
    using scoof::ws::WSStage;
    using scoof::ws::errc;
    using scoof::io::IOContext;
    using scoof::ws::WSClient;
    using namespace std::chrono_literals;
    using scoof::ws::test::DEADLINE;
    using scoof::ws::test::Recorder;
    using scoof::ws::test::connect_or_throw;
    using scoof::ws::test::run_with_deadline;

    // Market data only, and unlike stream.binance.com not blocked in any region.
    constexpr std::string_view BINANCE_HOST = "data-stream.binance.vision";
    constexpr std::string_view BOOK_TICKER = "btcusdt@bookTicker";

    WSEndpoint binance(const std::string_view target) {
        return {.host = std::string(BINANCE_HOST), .target = std::string(target)};
    }

    // The string value of `"key":"..."` in a flat JSON object.
    std::optional<std::string_view> string_field(const std::string_view json, const std::string_view key) {
        const std::string prefix = "\"" + std::string(key) + "\":\"";
        const auto start = json.find(prefix);
        if (start == std::string_view::npos) {
            return std::nullopt;
        }

        const auto value = start + prefix.size();
        const auto end = json.find('"', value);
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        return json.substr(value, end - value);
    }

    std::optional<double> number_field(const std::string_view json, const std::string_view key) {
        const auto text = string_field(json, key);
        if (!text) {
            return std::nullopt;
        }

        double value{};
        const auto [ptr, ec] = std::from_chars(text->data(), text->data() + text->size(), value);
        if (ec != std::errc{} || ptr != text->data() + text->size()) {
            return std::nullopt;
        }
        return value;
    }

    bool is_book_ticker(const std::string_view message) {
        return string_field(message, "s") == "BTCUSDT";
    }

    void expect_valid_book_ticker(const std::string_view message) {
        SCOPED_TRACE(message);
        ASSERT_TRUE(is_book_ticker(message));
        const auto bid = number_field(message, "b");
        const auto ask = number_field(message, "a");
        ASSERT_TRUE(bid.has_value());
        ASSERT_TRUE(ask.has_value());
        EXPECT_GT(*bid, 0.0);
        EXPECT_LE(*bid, *ask);
        EXPECT_TRUE(number_field(message, "B").has_value());
        EXPECT_TRUE(number_field(message, "A").has_value());
    }
}

TEST(WSClientTest, ReceivesStreamSelectedByTarget) {
    constexpr std::size_t wanted = 3;
    const IOContext context;
    Recorder rec(context);
    const WSClient* client = nullptr;
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks([&](std::string_view) {
        if (rec.messages.size() == wanted) {
            client->close();
        }
    })));
    client = &connected;

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    // A few more may arrive while the close handshake is in flight.
    ASSERT_GE(rec.messages.size(), wanted);
    for (const auto& message: rec.messages) {
        expect_valid_book_ticker(message);
    }
}

TEST(WSClientTest, SendsFramesQueuedBeforeHandshake) {
    const IOContext context;
    Recorder rec(context);
    const WSClient* client = nullptr;
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws"), rec.callbacks([&](const std::string_view message) {
        if (is_book_ticker(message)) {
            client->close();
        }
    })));
    client = &connected;
    // Queued before the loop even runs; must go out once the handshake is done.
    connected.send(R"({"method":"SUBSCRIBE","params":["btcusdt@bookTicker"],"id":1})");

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_GE(rec.messages.size(), 2u);
    EXPECT_EQ(rec.messages.front(), R"({"result":null,"id":1})");
    expect_valid_book_ticker(rec.messages.back());
}

TEST(WSClientTest, SendsFromInsideCallbacks) {
    const IOContext context;
    Recorder rec(context);
    std::optional<std::string> reply;
    const WSClient* client = nullptr;
    auto callbacks = rec.callbacks([&](const std::string_view message) {
        if (message.find(R"("id":7)") != std::string_view::npos) {
            reply = message;
            client->close();
        }
    });
    callbacks.on_open = [&] {
        ++rec.opens;
        client->send(R"({"method":"LIST_SUBSCRIPTIONS","id":7})");
    };
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks)));
    client = &connected;

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_TRUE(reply.has_value());
    EXPECT_EQ(*reply, R"({"result":["btcusdt@bookTicker"],"id":7})");
}

TEST(WSClientTest, SendsFromAnotherThreadInOrder) {
    const IOContext context;
    Recorder rec(context);
    std::atomic<bool> opened{false};
    std::vector<std::string> replies;
    const WSClient* client = nullptr;
    auto callbacks = rec.callbacks([&](const std::string_view message) {
        if (!is_book_ticker(message)) {
            replies.emplace_back(message);
            if (replies.size() == 3) {
                client->close();
            }
        }
    });
    callbacks.on_open = [&] {
        ++rec.opens;
        opened = true;
        opened.notify_one();
    };
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks)));
    client = &connected;

    // Binance allows at most 5 incoming messages a second.
    std::jthread sender([&connected, &opened] {
        opened.wait(false);
        for (int id = 1; id <= 3; ++id) {
            connected.send(std::format(R"({{"method":"LIST_SUBSCRIPTIONS","id":{}}})", id));
        }
    });
    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_EQ(replies.size(), 3u);
    for (int id = 1; id <= 3; ++id) {
        EXPECT_EQ(replies[id - 1], std::format(R"({{"result":["btcusdt@bookTicker"],"id":{}}})", id));
    }
}

TEST(WSClientTest, CloseWaitsForQueuedFrames) {
    const IOContext context;
    Recorder rec(context);
    const WSClient* client = nullptr;
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&] {
        ++rec.opens;
        client->send(R"({"method":"LIST_SUBSCRIPTIONS","id":1})");
        client->send(R"({"method":"LIST_SUBSCRIPTIONS","id":2})");
        client->close();
        client->send(R"({"method":"LIST_SUBSCRIPTIONS","id":3})"); // after close(): dropped
    };
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks)));
    client = &connected;

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    for (const auto& message: rec.messages) {
        EXPECT_EQ(message.find(R"("id":3)"), std::string::npos) << message;
    }
}

TEST(WSClientTest, PollDrivesConnectionWithoutBlocking) {
    const IOContext context;
    Recorder rec(context);
    const WSClient* client = nullptr;
    const WSClient connected = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks([&](std::string_view) {
        client->close();
    })));
    client = &connected;

    const auto deadline = std::chrono::steady_clock::now() + DEADLINE;
    while (rec.closes == 0 && std::chrono::steady_clock::now() < deadline) {
        static_cast<void>(context.poll());
        std::this_thread::yield();
    }

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_FALSE(rec.messages.empty());
    expect_valid_book_ticker(rec.messages.front());
}

TEST(WSClientTest, CloseWhileConnectingAborts) {
    const IOContext context;
    Recorder rec(context);
    const WSClient client = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks()));
    client.close();

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::aborted) << rec.close_error.message();
    EXPECT_TRUE(rec.messages.empty());
}

TEST(WSClientTest, ServerDisconnectEndsRun) {
    // Binance closes the connection with a policy violation when it gets a request it cannot parse.
    const IOContext context;
    Recorder rec(context);
    const WSClient client = connect_or_throw(WSClient::connect(context, binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks()));
    client.send("not json");

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_EQ(rec.close_error, errc::closed_by_server) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.close_code, 1008);
}

TEST(WSClientTest, UnresolvableHostFails) {
    const IOContext context;
    Recorder rec(context);
    const WSClient client = connect_or_throw(WSClient::connect(context, {.host = "nonexistent.invalid"}, rec.callbacks()));

    run_with_deadline(context);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_EQ(rec.close_error, errc::resolve_failed) << rec.close_error.message();
    EXPECT_EQ(rec.close_info.stage, WSStage::resolve);
    EXPECT_TRUE(rec.close_info.cause);
}
