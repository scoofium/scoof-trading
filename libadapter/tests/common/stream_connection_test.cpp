#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "WsTestServer.h"
#include "common/StreamConnection.h"
#include "ws/WSError.h"

namespace {
    using scoof::adapter::StreamCallbacks;
    using scoof::adapter::StreamConnection;
    using scoof::adapter::StreamOptions;
    using scoof::adapter::StreamProtocol;
    using scoof::io::IOContext;
    using scoof::test::WsTestServer;
    using scoof::ws::WSCloseInfo;
    using namespace std::chrono_literals;

    std::string joined(const std::string& prefix, const std::span<const std::string> topics) {
        std::string frame = prefix;
        for (std::size_t i = 0; i < topics.size(); ++i) {
            frame += (i == 0 ? "" : ",") + topics[i];
        }
        return frame;
    }

    // Readable frames, two topics to a frame, and a ping every 50 ms.
    StreamProtocol test_protocol() {
        return {
            .subscribe = [](const std::span<const std::string> topics) { return joined("sub:", topics); },
            .unsubscribe = [](const std::span<const std::string> topics) { return joined("unsub:", topics); },
            .max_topics_per_frame = 2,
            .ping = "ping",
            .ping_interval = 50ms,
        };
    }

    // Polls `context` until `done()` or `timeout`; whether `done()`.
    bool run_until(const IOContext& context, const std::function<bool()>& done, const std::chrono::milliseconds timeout = 5s) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (!done()) {
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            static_cast<void>(context.poll());
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    // Runs `context` for `duration`, whatever happens.
    void run_for(const IOContext& context, const std::chrono::milliseconds duration) {
        const auto until = std::chrono::steady_clock::now() + duration;
        run_until(context, [&] { return std::chrono::steady_clock::now() >= until; }, duration + 1s);
    }

    class StreamConnectionTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        StreamConnection& make(StreamProtocol protocol = test_protocol()) {
            StreamOptions options{.backoff = {.initial = 20ms, .max = 200ms, .jitter = 0.0}, .seed = 1};
            options.ws.ca_certificates = certificate.cert_pem;
            connection.emplace(context, scoof::ws::WSEndpoint{.host = "localhost", .port = server.port()}, std::move(protocol), StreamCallbacks{
                .on_connected = [this] { ++connects; },
                .on_message = [this](const std::string_view frame) { messages.emplace_back(frame); },
                .on_disconnected = [this](const WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                    disconnects.push_back(info);
                    retries.push_back(retry_in);
                },
            }, options);
            return *connection;
        }

        // What connection `index` sent, without its pings.
        std::vector<std::string> requests(const std::size_t index) const {
            std::vector<std::string> out;
            for (auto& text: server.received_on(index)) {
                if (text != "ping") {
                    out.push_back(std::move(text));
                }
            }
            return out;
        }

        static inline scoof::test::Certificate certificate;
        WsTestServer server{certificate};
        IOContext context;
        int connects = 0;
        std::vector<std::string> messages;
        std::vector<WSCloseInfo> disconnects;
        std::vector<std::chrono::milliseconds> retries;
        std::optional<StreamConnection> connection; // last, so it goes before what its callbacks use
    };
}

TEST_F(StreamConnectionTest, SubscribesToEverythingOnConnectInBatches) {
    auto& stream = make();
    for (const char* topic: {"c", "a", "b"}) {
        stream.subscribe(topic);
    }
    stream.start();

    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub:a,b", "sub:c"}));
    EXPECT_TRUE(stream.connected());
    EXPECT_EQ(connects, 1);
}

TEST_F(StreamConnectionTest, ChangesInOneTurnGoOutTogether) {
    auto& stream = make();
    stream.subscribe("a");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));

    stream.subscribe("x");
    stream.subscribe("y");
    stream.subscribe("z");
    stream.unsubscribe("z"); // subscribed and unsubscribed in the same turn: never sent
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));
    run_for(context, 50ms);
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub:a", "sub:x,y"}));
}

TEST_F(StreamConnectionTest, CountsSubscriptionsPerTopic) {
    auto& stream = make();
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));

    stream.subscribe("a");
    stream.subscribe("a");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));
    stream.unsubscribe("a"); // one left
    run_for(context, 50ms);
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub:a"}));
    EXPECT_EQ(stream.subscriptions(), 1u);

    stream.unsubscribe("a");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));
    EXPECT_EQ(requests(0).back(), "unsub:a");
    EXPECT_EQ(stream.subscriptions(), 0u);
    stream.unsubscribe("a"); // nothing to undo
    run_for(context, 30ms);
    EXPECT_EQ(requests(0).size(), 2u);
}

TEST_F(StreamConnectionTest, PingsWhileOpenAndPassesMessagesOn) {
    auto& stream = make();
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    server.send("hello");
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() >= 3; }));
    EXPECT_EQ(server.received_on(0), (std::vector<std::string>{"ping", "ping", "ping"}));
    ASSERT_TRUE(run_until(context, [&] { return !messages.empty(); }));
    EXPECT_EQ(messages, (std::vector<std::string>{"hello"}));
}

TEST_F(StreamConnectionTest, ReconnectsAndSubscribesAgain) {
    auto& stream = make();
    stream.subscribe("a");
    stream.subscribe("b");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return requests(1).size() == 1; }));
    EXPECT_EQ(requests(1), (std::vector<std::string>{"sub:a,b"}));
    EXPECT_EQ(connects, 2);
    ASSERT_EQ(disconnects.size(), 1u);
    EXPECT_EQ(disconnects[0].error, scoof::ws::errc::connection_lost);
    EXPECT_EQ(retries, (std::vector{20ms}));
}

TEST_F(StreamConnectionTest, DelaysGrowWhileConnectionsDoNotHold) {
    auto& stream = make();
    stream.start();
    for (std::size_t i = 0; i < 3; ++i) {
        ASSERT_TRUE(run_until(context, [&] { return server.connections() == i + 1 && stream.connected(); }));
        server.drop();
        ASSERT_TRUE(run_until(context, [&] { return disconnects.size() == i + 1; }));
    }
    EXPECT_EQ(retries, (std::vector{20ms, 40ms, 80ms}));
}

TEST_F(StreamConnectionTest, StopClosesWithoutReconnecting) {
    auto& stream = make();
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    stream.stop();
    run_for(context, 150ms);
    EXPECT_FALSE(stream.connected());
    EXPECT_EQ(server.connections(), 1u);
    EXPECT_TRUE(disconnects.empty());

    stream.start(); // and again
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    EXPECT_EQ(server.connections(), 2u);
}

TEST_F(StreamConnectionTest, LoginGoesFirstAndSubscriptionsWaitForIt) {
    StreamProtocol protocol = test_protocol();
    protocol.login = [] { return std::string("login"); };
    auto& stream = make(std::move(protocol));
    stream.subscribe("a");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));
    run_for(context, 30ms);
    EXPECT_EQ(requests(0), (std::vector<std::string>{"login"}));
    EXPECT_FALSE(stream.connected());
    EXPECT_EQ(connects, 0);

    stream.logged_in();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));
    EXPECT_EQ(requests(0).back(), "sub:a");
    EXPECT_EQ(connects, 1);
}

TEST_F(StreamConnectionTest, FailedTlsSetupIsRetriedLikeAnyFailure) {
    StreamOptions options{.backoff = {.initial = 20ms, .jitter = 0.0}, .seed = 1};
    options.ws.ca_certificates = "not a certificate";
    StreamConnection stream(context, {.host = "localhost", .port = server.port()}, test_protocol(), {
        .on_disconnected = [this](const WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
            disconnects.push_back(info);
            retries.push_back(retry_in);
        },
    }, options);
    stream.start();
    EXPECT_TRUE(disconnects.empty()); // reported from the loop, not from start()
    ASSERT_TRUE(run_until(context, [&] { return disconnects.size() == 2; }));
    EXPECT_EQ(disconnects[0].error, scoof::ws::errc::ca_certificates_invalid);
    EXPECT_EQ(retries, (std::vector{20ms, 40ms}));
    stream.stop();
}

TEST_F(StreamConnectionTest, DestroyedConnectionCallsNothing) {
    auto& stream = make();
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    connection.reset();
    server.send("too late");
    run_for(context, 100ms);
    EXPECT_TRUE(messages.empty());
    EXPECT_TRUE(disconnects.empty());
}
