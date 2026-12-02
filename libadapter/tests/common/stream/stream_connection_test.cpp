#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "WsTestServer.h"
#include "adapter/common/stream/StreamConnection.h"
#include "connect/ws/error/WSError.h"
#include "support/adapter_test_utils.h"

namespace {
    using scoof::adapter::StreamCallbacks;
    using scoof::adapter::StreamConnection;
    using scoof::adapter::StreamOptions;
    using scoof::adapter::StreamProtocol;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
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

    // Readable frames, two topics to a frame, and a ping every 50 ms; with `ids`, a subscribe
    // shows its request id: "sub#1:a,b".
    StreamProtocol test_protocol(const bool ids = false) {
        return {
            .subscribe = [ids](const std::span<const std::string> topics, const std::string_view id) {
                return joined(ids ? "sub#" + std::string(id) + ":" : "sub:", topics);
            },
            .unsubscribe = [](const std::span<const std::string> topics, std::string_view) { return joined("unsub:", topics); },
            .max_topics_per_frame = 2,
            .ping = "ping",
            .ping_interval = 50ms,
        };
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
                .on_refused = [this](const std::string_view topic) { refused.emplace_back(topic); },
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
        std::vector<std::string> refused;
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

TEST_F(StreamConnectionTest, ResubscribeUnsubscribesThenSubscribesAgain) {
    auto& stream = make();
    stream.subscribe("a");
    stream.subscribe("a");
    stream.resubscribe("a"); // not connected: connecting subscribes anyway
    stream.resubscribe("b"); // never subscribed
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));

    stream.resubscribe("a");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 3; }));
    run_for(context, 50ms);
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub:a", "unsub:a", "sub:a"}));
    EXPECT_EQ(stream.subscriptions(), 1u);
    stream.unsubscribe("a");
    EXPECT_TRUE(stream.subscribed("a")); // its count kept

    // An unsubscribe cancelled by a subscribe in one turn sends nothing; a resubscribe still does.
    stream.unsubscribe("a");
    stream.subscribe("a");
    stream.resubscribe("a");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 5; }));
    run_for(context, 50ms);
    EXPECT_EQ(requests(0).size(), 5u);
    EXPECT_EQ(requests(0)[3], "unsub:a");
    EXPECT_EQ(requests(0)[4], "sub:a");
}

TEST_F(StreamConnectionTest, ATopicTheVenueHasNotIsFoundAndDropped) {
    auto& stream = make(test_protocol(true));
    stream.subscribe("a");
    stream.subscribe("bad");
    stream.subscribe("bad"); // twice: dropped all the same
    stream.subscribe("c");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub#1:a,bad", "sub#2:c"}));

    // The venue refuses the request with "bad": its topics are asked for again, one a request,
    // and then "bad" alone.
    stream.refused("1");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 4; }));
    EXPECT_EQ(requests(0)[2], "sub#3:a");
    EXPECT_EQ(requests(0)[3], "sub#4:bad");
    EXPECT_TRUE(refused.empty());
    stream.refused("4");
    EXPECT_EQ(refused, (std::vector<std::string>{"bad"}));
    EXPECT_FALSE(stream.subscribed("bad"));
    EXPECT_EQ(stream.subscriptions(), 2u);

    // Ids unknown, or answered already, change nothing; nor does unsubscribing what was dropped.
    stream.refused("4");
    stream.refused("99");
    stream.unsubscribe("bad");
    run_for(context, 50ms);
    EXPECT_EQ(requests(0).size(), 4u);
    EXPECT_EQ(refused.size(), 1u);

    // Nor is it asked for on reconnecting.
    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !requests(1).empty(); }));
    run_for(context, 50ms);
    EXPECT_EQ(requests(1), (std::vector<std::string>{"sub#5:a,c"}));
    stream.refused("3"); // of the connection before
    EXPECT_EQ(stream.subscriptions(), 2u);
}

TEST_F(StreamConnectionTest, ARefusedTopicUnsubscribedFromMeanwhileIsLeftAlone) {
    auto& stream = make(test_protocol(true));
    stream.subscribe("a");
    stream.subscribe("b");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));
    stream.unsubscribe("b");
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 2; }));

    stream.refused("1"); // only "a" is asked for again
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 3; }));
    run_for(context, 50ms);
    EXPECT_EQ(requests(0), (std::vector<std::string>{"sub#1:a,b", "unsub:b", "sub#2:a"}));
    stream.refused("2");
    EXPECT_EQ(refused, (std::vector<std::string>{"a"}));
    EXPECT_EQ(stream.subscriptions(), 0u);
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

namespace {
    // A test whose stream finds its endpoint through a source, which the test answers.
    class StreamSourceTest: public StreamConnectionTest {
    protected:
        StreamConnection& make_with(StreamConnection::EndpointSource source) {
            StreamOptions options{.backoff = {.initial = 20ms, .max = 200ms, .jitter = 0.0}, .seed = 1};
            options.ws.ca_certificates = certificate.cert_pem;
            connection.emplace(context, std::move(source), test_protocol(), StreamCallbacks{
                .on_connected = [this] { ++connects; },
                .on_disconnected = [this](const WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                    disconnects.push_back(info);
                    retries.push_back(retry_in);
                },
            }, options);
            return *connection;
        }

        [[nodiscard]]
        scoof::ws::WSEndpoint endpoint() const {
            return {.host = "localhost", .port = server.port()};
        }
    };
}

TEST_F(StreamSourceTest, TheSourceIsAskedBeforeEachConnection) {
    int lookups = 0;
    auto& stream = make_with([&](StreamConnection::EndpointHandler done) {
        ++lookups;
        done(endpoint());
    });
    stream.subscribe("a");
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));
    EXPECT_EQ(lookups, 1);

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return requests(1).size() == 1; }));
    EXPECT_EQ(lookups, 2);
    EXPECT_EQ(connects, 2);
    EXPECT_EQ(disconnects.size(), 1u);
}

TEST_F(StreamSourceTest, NoEndpointIsTriedAgainAfterTheDelayUntold) {
    int lookups = 0;
    auto& stream = make_with([&](StreamConnection::EndpointHandler done) {
        ++lookups;
        done(lookups < 3 ? std::nullopt : std::optional(endpoint()));
    });
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    EXPECT_EQ(lookups, 3);
    EXPECT_TRUE(disconnects.empty()); // the source tells why, not the connection
    EXPECT_EQ(server.connections(), 1u);
}

TEST_F(StreamSourceTest, AnAnswerAfterStopDoesNothing) {
    std::vector<StreamConnection::EndpointHandler> pending;
    auto& stream = make_with([&](StreamConnection::EndpointHandler done) { pending.push_back(std::move(done)); });
    stream.start();
    ASSERT_EQ(pending.size(), 1u);
    stream.stop();
    std::move(pending[0])(endpoint());
    run_for(context, 100ms);
    EXPECT_EQ(server.connections(), 0u);

    // Nor does one of a lookup before the connection was started again.
    stream.start();
    ASSERT_EQ(pending.size(), 2u);
    std::move(pending[1])(endpoint());
    ASSERT_TRUE(run_until(context, [&] { return stream.connected(); }));
    EXPECT_EQ(server.connections(), 1u);
}

TEST_F(StreamSourceTest, AnAnswerAfterTheConnectionIsGoneDoesNothing) {
    std::vector<StreamConnection::EndpointHandler> pending;
    auto& stream = make_with([&](StreamConnection::EndpointHandler done) { pending.push_back(std::move(done)); });
    stream.start();
    ASSERT_EQ(pending.size(), 1u);
    connection.reset();
    std::move(pending[0])(endpoint());
    run_for(context, 100ms);
    EXPECT_EQ(server.connections(), 0u);
}

TEST_F(StreamConnectionTest, ReconnectClosesAndConnectsAgain) {
    auto& stream = make();
    stream.subscribe("a");
    stream.reconnect(); // not connected: nothing
    stream.start();
    ASSERT_TRUE(run_until(context, [&] { return requests(0).size() == 1; }));

    stream.reconnect();
    ASSERT_TRUE(run_until(context, [&] { return requests(1).size() == 1; }));
    EXPECT_EQ(requests(1), (std::vector<std::string>{"sub:a"}));
    EXPECT_EQ(connects, 2);
    EXPECT_EQ(disconnects.size(), 1u);
}
