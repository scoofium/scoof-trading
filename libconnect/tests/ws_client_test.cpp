// Integration tests for WSClient against Binance's public market data streams.
// They need internet access; `ctest -LE network` leaves them out.

#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <format>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "ws/WSClient.h"

namespace {
    using scoof::ws::Callbacks;
    using scoof::ws::Endpoint;
    using scoof::ws::WSClient;
    using namespace std::chrono_literals;

    // Market data only, and unlike stream.binance.com not blocked in any region.
    constexpr std::string_view BINANCE_HOST = "data-stream.binance.vision";
    constexpr std::string_view BOOK_TICKER = "btcusdt@bookTicker";
    constexpr auto DEADLINE = 30s;

    Endpoint binance(const std::string_view target) {
        return {.host = std::string(BINANCE_HOST), .target = std::string(target)};
    }

    // What the callbacks saw.
    struct Recorder final {
        int opens{};
        int closes{};
        std::error_code close_error;
        std::vector<std::string> messages;

        // Callbacks that only record; `on_message` also runs `react` after recording.
        Callbacks callbacks(std::function<void(std::string_view)> react = {}) {
            return {
                .on_open = [this] { ++opens; },
                .on_message = [this, react = std::move(react)](const std::string_view message) {
                    messages.emplace_back(message);
                    if (react) {
                        react(message);
                    }
                },
                .on_close = [this](const std::error_code ec) {
                    ++closes;
                    close_error = ec;
                },
            };
        }
    };

    // Runs the loop, stopping it if the connection has not ended within DEADLINE.
    void run_with_deadline(const WSClient& client) {
        std::jthread watchdog([&client](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, DEADLINE, [&stop] { return stop.stop_requested(); })) {
                client.stop();
            }
        });
        client.run();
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
    const WSClient client;
    Recorder rec;
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks([&](std::string_view) {
        if (rec.messages.size() == wanted) {
            client.close();
        }
    }));

    run_with_deadline(client);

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
    const WSClient client;
    Recorder rec;
    client.connect(binance("/ws"), rec.callbacks([&](const std::string_view message) {
        if (is_book_ticker(message)) {
            client.close();
        }
    }));
    // Queued before the loop even runs; must go out once the handshake is done.
    client.send(R"({"method":"SUBSCRIBE","params":["btcusdt@bookTicker"],"id":1})");

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_GE(rec.messages.size(), 2u);
    EXPECT_EQ(rec.messages.front(), R"({"result":null,"id":1})");
    expect_valid_book_ticker(rec.messages.back());
}

TEST(WSClientTest, SendsFromInsideCallbacks) {
    const WSClient client;
    Recorder rec;
    std::optional<std::string> reply;
    auto callbacks = rec.callbacks([&](const std::string_view message) {
        if (message.find(R"("id":7)") != std::string_view::npos) {
            reply = message;
            client.close();
        }
    });
    callbacks.on_open = [&] {
        ++rec.opens;
        client.send(R"({"method":"LIST_SUBSCRIPTIONS","id":7})");
    };
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks));

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_TRUE(reply.has_value());
    EXPECT_EQ(*reply, R"({"result":["btcusdt@bookTicker"],"id":7})");
}

TEST(WSClientTest, SendsFromAnotherThreadInOrder) {
    const WSClient client;
    Recorder rec;
    std::atomic<bool> opened{false};
    std::vector<std::string> replies;
    auto callbacks = rec.callbacks([&](const std::string_view message) {
        if (!is_book_ticker(message)) {
            replies.emplace_back(message);
            if (replies.size() == 3) {
                client.close();
            }
        }
    });
    callbacks.on_open = [&] {
        ++rec.opens;
        opened = true;
        opened.notify_one();
    };
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks));

    // Binance allows at most 5 incoming messages a second.
    std::jthread sender([&client, &opened] {
        opened.wait(false);
        for (int id = 1; id <= 3; ++id) {
            client.send(std::format(R"({{"method":"LIST_SUBSCRIPTIONS","id":{}}})", id));
        }
    });
    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_EQ(replies.size(), 3u);
    for (int id = 1; id <= 3; ++id) {
        EXPECT_EQ(replies[id - 1], std::format(R"({{"result":["btcusdt@bookTicker"],"id":{}}})", id));
    }
}

TEST(WSClientTest, CloseWaitsForQueuedFrames) {
    const WSClient client;
    Recorder rec;
    auto callbacks = rec.callbacks();
    callbacks.on_open = [&] {
        ++rec.opens;
        client.send(R"({"method":"LIST_SUBSCRIPTIONS","id":1})");
        client.send(R"({"method":"LIST_SUBSCRIPTIONS","id":2})");
        client.close();
        client.send(R"({"method":"LIST_SUBSCRIPTIONS","id":3})"); // after close(): dropped
    };
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), std::move(callbacks));

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    for (const auto& message: rec.messages) {
        EXPECT_EQ(message.find(R"("id":3)"), std::string::npos) << message;
    }
}

TEST(WSClientTest, PollDrivesConnectionWithoutBlocking) {
    const WSClient client;
    Recorder rec;
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks([&](std::string_view) {
        client.close();
    }));

    const auto deadline = std::chrono::steady_clock::now() + DEADLINE;
    while (rec.closes == 0 && std::chrono::steady_clock::now() < deadline) {
        static_cast<void>(client.poll());
        std::this_thread::yield();
    }

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
    EXPECT_FALSE(rec.close_error) << rec.close_error.message();
    ASSERT_FALSE(rec.messages.empty());
    expect_valid_book_ticker(rec.messages.front());
}

TEST(WSClientTest, CloseWhileConnectingAborts) {
    const WSClient client;
    Recorder rec;
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks());
    client.close();

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_TRUE(rec.close_error);
    EXPECT_TRUE(rec.messages.empty());
}

TEST(WSClientTest, ServerDisconnectEndsRun) {
    // Binance drops the connection when it gets a request it cannot parse.
    const WSClient client;
    Recorder rec;
    client.connect(binance("/ws/" + std::string(BOOK_TICKER)), rec.callbacks());
    client.send("not json");

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 1);
}

TEST(WSClientTest, UnresolvableHostFails) {
    const WSClient client;
    Recorder rec;
    client.connect({.host = "nonexistent.invalid"}, rec.callbacks());

    run_with_deadline(client);

    ASSERT_EQ(rec.closes, 1) << "timed out";
    EXPECT_EQ(rec.opens, 0);
    EXPECT_TRUE(rec.close_error);
}
