#include <gtest/gtest.h>

#include <any>
#include <string>
#include <vector>

#include "MessageBus.h"

using scoof::MessageBus;

namespace {
    struct Recorder {
        std::vector<std::string> log;

        scoof::MessageHandler handler(std::string tag) {
            return [this, tag = std::move(tag)](const std::any& m) {
                log.push_back(tag + ":" + std::any_cast<std::string>(m));
            };
        }
    };
}

TEST(MessageBusMatch, Wildcards) {
    static_assert(MessageBus::matches("data.quotes.BTC", "data.quotes.BTC"));
    static_assert(!MessageBus::matches("data.quotes.BTC", "data.quotes.ETH"));
    static_assert(MessageBus::matches("*", ""));
    static_assert(MessageBus::matches("data.*", "data.quotes.BTC"));
    static_assert(MessageBus::matches("data.*.BTC", "data.quotes.BTC"));
    static_assert(!MessageBus::matches("data.*.BTC", "data.quotes.ETH"));
    static_assert(MessageBus::matches("*.BTC*", "data.BTCUSDT"));
    static_assert(MessageBus::matches("BT?", "BTC"));
    static_assert(!MessageBus::matches("BT?", "BT"));
    static_assert(!MessageBus::matches("BT?", "BTCC"));
    static_assert(MessageBus::matches("a*b*c", "aXXbYYc"));
    static_assert(!MessageBus::matches("a*b*c", "aXXbYY"));
    static_assert(!MessageBus::matches("", "x"));
}

TEST(MessageBusEndpoint, SendDeliversToHandler) {
    MessageBus bus;
    Recorder r;
    EXPECT_TRUE(bus.register_endpoint("Exec", r.handler("exec")));
    EXPECT_TRUE(bus.is_registered("Exec"));

    EXPECT_TRUE(bus.send("Exec", std::string("order")));
    EXPECT_EQ(r.log, std::vector<std::string>{"exec:order"});
    EXPECT_EQ(bus.sent_count(), 1u);
}

TEST(MessageBusEndpoint, SendToUnknownEndpointFails) {
    MessageBus bus;
    EXPECT_FALSE(bus.send("Nope", std::string("x")));
    EXPECT_EQ(bus.sent_count(), 0u);
}

TEST(MessageBusEndpoint, DuplicateRegistrationRejectedAndKeepsOriginal) {
    MessageBus bus;
    Recorder r;
    EXPECT_TRUE(bus.register_endpoint("Exec", r.handler("first")));
    EXPECT_FALSE(bus.register_endpoint("Exec", r.handler("second")));

    bus.send("Exec", std::string("m"));
    EXPECT_EQ(r.log, std::vector<std::string>{"first:m"});
}

TEST(MessageBusEndpoint, Deregister) {
    MessageBus bus;
    Recorder r;
    bus.register_endpoint("B", r.handler("b"));
    bus.register_endpoint("A", r.handler("a"));
    EXPECT_EQ(bus.endpoints(), (std::vector<std::string>{"A", "B"}));

    EXPECT_TRUE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.is_registered("A"));
    EXPECT_FALSE(bus.send("A", std::string("x")));
}

TEST(MessageBusEndpoint, HandlerMayDeregisterItself) {
    MessageBus bus;
    int calls = 0;
    bus.register_endpoint("Once", [&](const std::any&) {
        ++calls;
        bus.deregister_endpoint("Once");
    });
    EXPECT_TRUE(bus.send("Once", 0));
    EXPECT_FALSE(bus.send("Once", 0));
    EXPECT_EQ(calls, 1);
}

TEST(MessageBusPubSub, PublishReachesMatchingSubscribersOnly) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("data.quotes.BTC", r.handler("btc"));
    bus.subscribe("data.quotes.*", r.handler("all"));
    bus.subscribe("data.trades.*", r.handler("trades"));

    EXPECT_EQ(bus.publish("data.quotes.BTC", std::string("q")), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"btc:q", "all:q"}));
    EXPECT_EQ(bus.pub_count(), 1u);
}

TEST(MessageBusPubSub, PublishWithoutSubscribersIsNoOp) {
    MessageBus bus;
    EXPECT_EQ(bus.publish("nobody", std::string("x")), 0u);
    EXPECT_EQ(bus.pub_count(), 1u);
}

TEST(MessageBusPubSub, HigherPriorityRunsFirstTiesInSubscriptionOrder) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("t", r.handler("low"), -1);
    bus.subscribe("t", r.handler("mid1"));
    bus.subscribe("t", r.handler("high"), 10);
    bus.subscribe("t", r.handler("mid2"));

    bus.publish("t", std::string("m"));
    EXPECT_EQ(r.log, (std::vector<std::string>{"high:m", "mid1:m", "mid2:m", "low:m"}));
}

TEST(MessageBusPubSub, Unsubscribe) {
    MessageBus bus;
    Recorder r;
    const auto id = bus.subscribe("t", r.handler("a"));
    EXPECT_TRUE(bus.is_subscribed(id));
    EXPECT_TRUE(bus.has_subscribers("t"));

    EXPECT_TRUE(bus.unsubscribe(id));
    EXPECT_FALSE(bus.unsubscribe(id));
    EXPECT_FALSE(bus.is_subscribed(id));
    EXPECT_FALSE(bus.has_subscribers("t"));
    EXPECT_EQ(bus.publish("t", std::string("m")), 0u);
    EXPECT_TRUE(r.log.empty());
}

TEST(MessageBusPubSub, SubscribeInvalidatesCachedMatches) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("t", r.handler("a"));
    bus.publish("t", std::string("1")); // populates the cache
    bus.subscribe("*", r.handler("b"));
    bus.publish("t", std::string("2"));
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "a:2", "b:2"}));
}

TEST(MessageBusPubSub, UnsubscribeDuringPublishSkipsRemovedSubscriber) {
    MessageBus bus;
    Recorder r;
    MessageBus::SubscriptionId second = 0;
    bus.subscribe("t", [&](const std::any&) { bus.unsubscribe(second); }, 1);
    second = bus.subscribe("t", r.handler("second"));

    EXPECT_EQ(bus.publish("t", std::string("m")), 1u);
    EXPECT_TRUE(r.log.empty());
}

TEST(MessageBusPubSub, SubscribeDuringPublishTakesEffectNextPublish) {
    MessageBus bus;
    Recorder r;
    bool added = false;
    bus.subscribe("t", [&](const std::any&) {
        if (!added) {
            added = true;
            bus.subscribe("t", r.handler("late"));
        }
    });

    bus.publish("t", std::string("1"));
    EXPECT_TRUE(r.log.empty());
    bus.publish("t", std::string("2"));
    EXPECT_EQ(r.log, std::vector<std::string>{"late:2"});
}

TEST(MessageBusPubSub, PatternsAreDistinctAndSorted) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("b", r.handler("1"));
    bus.subscribe("a", r.handler("2"));
    bus.subscribe("b", r.handler("3"));
    EXPECT_EQ(bus.patterns(), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(bus.subscription_count(), 3u);
}

TEST(MessageBusRequestResponse, RoundTrip) {
    MessageBus bus;
    std::string answer;
    bus.register_endpoint("Svc", [&](const std::any& m) {
        const auto& req = std::any_cast<const MessageBus::Request&>(m);
        EXPECT_EQ(std::any_cast<std::string>(req.payload), "ping");
        bus.response(req.id, std::string("pong"));
    });

    const auto id = bus.request("Svc", std::string("ping"), [&](const std::any& m) {
        answer = std::any_cast<std::string>(m);
    });

    EXPECT_NE(id, 0u);
    EXPECT_EQ(answer, "pong");
    EXPECT_EQ(bus.pending_requests(), 0u);
    EXPECT_EQ(bus.req_count(), 1u);
    EXPECT_EQ(bus.res_count(), 1u);
}

TEST(MessageBusRequestResponse, DeferredResponseAndSingleUse) {
    MessageBus bus;
    MessageBus::CorrelationId pending = 0;
    int calls = 0;
    bus.register_endpoint("Svc", [&](const std::any& m) {
        pending = std::any_cast<const MessageBus::Request&>(m).id;
    });

    const auto id = bus.request("Svc", 1, [&](const std::any&) { ++calls; });
    EXPECT_EQ(id, pending);
    EXPECT_EQ(bus.pending_requests(), 1u);
    EXPECT_EQ(calls, 0);

    EXPECT_TRUE(bus.response(id, 2));
    EXPECT_FALSE(bus.response(id, 2));
    EXPECT_EQ(calls, 1);
}

TEST(MessageBusRequestResponse, UnknownEndpointAndIdFail) {
    MessageBus bus;
    EXPECT_EQ(bus.request("Nope", 1, [](const std::any&) {}), 0u);
    EXPECT_EQ(bus.pending_requests(), 0u);
    EXPECT_EQ(bus.req_count(), 0u);
    EXPECT_FALSE(bus.response(42, 1));
}

TEST(MessageBusRequestResponse, CorrelationIdsAreUnique) {
    MessageBus bus;
    bus.register_endpoint("Svc", [](const std::any&) {});
    const auto a = bus.request("Svc", 1, [](const std::any&) {});
    const auto b = bus.request("Svc", 1, [](const std::any&) {});
    EXPECT_NE(a, b);
    EXPECT_EQ(bus.pending_requests(), 2u);
}
