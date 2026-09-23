#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../lib/bus/MessageBus.h"

using Bus = scoof::MessageBus<std::string>;
using MessageBus = Bus;

namespace {
    struct Recorder {
        std::vector<std::string> log;

        Bus::MessageHandler handler(std::string tag) {
            return [this, tag = std::move(tag)](const std::string& m) {
                log.push_back(tag + ":" + m);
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
    const auto entry1 = bus.register_endpoint("B", r.handler("b"));
    EXPECT_TRUE(entry1);

    const auto entry2 = bus.register_endpoint("B", r.handler("b"));
    EXPECT_FALSE(entry2);

    const auto entry3 = bus.register_endpoint("A", r.handler("a"));
    EXPECT_TRUE(entry3);

    EXPECT_TRUE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.is_registered("A"));
    EXPECT_FALSE(bus.send("A", std::string("x")));
}

TEST(MessageBusEndpoint, HandlerMayDeregisterItself) {
    MessageBus bus;
    int calls = 0;
    const auto entry1 = bus.register_endpoint("Once", [&](const std::string&) {
        ++calls;
        const auto is_removed = bus.deregister_endpoint("Once");
        EXPECT_TRUE(is_removed);
    });

    EXPECT_TRUE(entry1);
    EXPECT_TRUE(bus.send("Once", "x"));
    EXPECT_FALSE(bus.send("Once", "x"));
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
    EXPECT_TRUE(bus.has_subscribers("t"));

    EXPECT_TRUE(bus.unsubscribe(id)); // the handle is dead now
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
    MessageBus::SubscriptionId second; // assigned before any handler runs
    bus.subscribe("t", [&](const std::string&) { bus.unsubscribe(second); }, 1);
    second = bus.subscribe("t", r.handler("second"));

    EXPECT_EQ(bus.publish("t", std::string("m")), 1u);
    EXPECT_TRUE(r.log.empty());
}

TEST(MessageBusPubSub, SubscribeDuringPublishTakesEffectNextPublish) {
    MessageBus bus;
    Recorder r;
    bool added = false;
    bus.subscribe("t", [&](const std::string&) {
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
    const auto registered = bus.register_service("Svc", [&](const MessageBus::CorrelationId id, const std::string& req) {
        EXPECT_EQ(req, "ping");
        bus.response(id, "pong");
    });
    EXPECT_TRUE(registered);
    const auto id = bus.request("Svc", "ping", [&](const std::string& m) { answer = m; });

    EXPECT_TRUE(id.has_value());
    EXPECT_EQ(answer, "pong");
    EXPECT_EQ(bus.pending_requests(), 0u);
    EXPECT_EQ(bus.req_count(), 1u);
    EXPECT_EQ(bus.res_count(), 1u);
}

TEST(MessageBusRequestResponse, DeferredResponse) {
    MessageBus bus;
    std::optional<MessageBus::CorrelationId> pending;
    int calls = 0;
    const auto registered = bus.register_service("Svc", [&](const MessageBus::CorrelationId id, const std::string&) {
        pending = id;
    });
    EXPECT_TRUE(registered);

    const auto id = bus.request("Svc", "a", [&](const std::string&) {
        ++calls;
    });

    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(*id, pending);
    EXPECT_EQ(bus.pending_requests(), 1u);
    EXPECT_EQ(calls, 0);

    EXPECT_TRUE(bus.response(*id, "b")); // the handle is dead now
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(bus.pending_requests(), 0u);
}

TEST(MessageBusRequestResponse, RepeatedResponseDuringDispatchReturnsFalse) {
    MessageBus bus;
    int calls = 0;
    bool first = false, second = true;
    const auto registered = bus.register_service("Svc", [&](const MessageBus::CorrelationId id, const std::string&) {
        first = bus.response(id, "b");
        second = bus.response(id, "b"); // node is retired but still alive
    });
    EXPECT_TRUE(registered);

    bus.request("Svc", "a", [&](const std::string&) { ++calls; });
    EXPECT_TRUE(first);
    EXPECT_FALSE(second);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(bus.pending_requests(), 0u);
    EXPECT_EQ(bus.res_count(), 1u);
}

TEST(MessageBusRequestResponse, UnknownServiceFails) {
    MessageBus bus;
    const auto entry1 = bus.register_endpoint("Plain", [](const std::string&) {});
    EXPECT_TRUE(entry1);
    EXPECT_FALSE(bus.request("Nope", "a", [](const std::string&) {}).has_value());
    EXPECT_FALSE(bus.request("Plain", "a", [](const std::string&) {}).has_value()); // not a service
    EXPECT_EQ(bus.pending_requests(), 0u);
    EXPECT_EQ(bus.req_count(), 0u);
}

TEST(MessageBusRequestResponse, CorrelationIdsAreUnique) {
    MessageBus bus;
    const auto registered = bus.register_service("Svc", [](MessageBus::CorrelationId, const std::string&) {});
    EXPECT_TRUE(registered);
    const auto a = bus.request("Svc", "a", [](const std::string&) {});
    const auto b = bus.request("Svc", "a", [](const std::string&) {});
    ASSERT_TRUE(a.has_value() && b.has_value());
    EXPECT_NE(*a, *b);
    EXPECT_EQ(bus.pending_requests(), 2u);
}

TEST(MessageBusTyped, VariantMessagesDispatchWithoutTypeErasure) {
    struct Quote { int px; };
    struct Trade { int qty; };
    scoof::MessageBus<std::variant<Quote, Trade>> bus;

    int px = 0, qty = 0;
    bus.subscribe("t", [&](const auto& m) {
        if (const auto* q = std::get_if<Quote>(&m)) px = q->px;
        if (const auto* tr = std::get_if<Trade>(&m)) qty = tr->qty;
    });
    bus.publish("t", Quote{7});
    bus.publish("t", Trade{3});
    EXPECT_EQ(px, 7);
    EXPECT_EQ(qty, 3);
}

TEST(MessageBusPubSub, SelfUnsubscribeDuringNestedPublishIsSafe) {
    MessageBus bus;
    Recorder r;
    MessageBus::SubscriptionId self;
    self = bus.subscribe("outer", [&](const std::string&) {
        bus.publish("inner", "x"); // nested publish must not purge nodes the outer one still uses
        bus.unsubscribe(self);
    });
    bus.subscribe("outer", r.handler("after"));
    bus.subscribe("inner", r.handler("inner"));

    EXPECT_EQ(bus.publish("outer", "m"), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"inner:x", "after:m"}));
    EXPECT_EQ(bus.subscription_count(), 2u);
    EXPECT_EQ(bus.publish("outer", "m"), 1u);
}

TEST(MessageBusPubSub, NestedPublishSeesSubscriberAddedMidPublish) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("inner", r.handler("first"));
    bus.publish("inner", "warm"); // populate the cache the handler is about to invalidate
    r.log.clear();
    bus.subscribe("outer", [&](const std::string&) {
        bus.subscribe("inner", r.handler("second"));
        bus.publish("inner", "x");
    });

    bus.publish("outer", "m");
    EXPECT_EQ(r.log, (std::vector<std::string>{"first:x", "second:x"}));
}

TEST(MessageBusEndpoint, LookupsAcceptStringView) {
    MessageBus bus;
    const auto entry1 = bus.register_endpoint("Exec", [](const std::string&) {});
    EXPECT_TRUE(entry1);
    constexpr std::string_view name = "Exec";
    EXPECT_TRUE(bus.is_registered(name));
    EXPECT_TRUE(bus.send(name, "x"));
    EXPECT_TRUE(bus.deregister_endpoint(name));
}

TEST(MessageBusPubSub, ThrowingHandlerDoesNotBreakLaterCleanup) {
    MessageBus bus;
    auto self = bus.subscribe("t", [&](const std::string&) { throw 1; });
    EXPECT_THROW(bus.publish("t", "m"), int);

    EXPECT_TRUE(bus.unsubscribe(self)); // depth was restored, so the node is erased right away
    EXPECT_EQ(bus.subscription_count(), 0u);
    EXPECT_EQ(bus.publish("t", "m"), 0u);
}

TEST(MessageBusEndpoint, ServiceMayDeregisterItselfAndReregister) {
    MessageBus bus;
    std::string answer;
    const auto registered = bus.register_service("Svc", [&](const MessageBus::CorrelationId id, const std::string&) {
        const auto is_removed = bus.deregister_service("Svc");
        EXPECT_TRUE(is_removed);
        EXPECT_TRUE(bus.register_service("Svc", [](MessageBus::CorrelationId, const std::string&) {}));
        bus.response(id, "done"); // still running from the retired node
    });

    EXPECT_TRUE(registered);
    bus.request("Svc", "a", [&](const std::string& m) { answer = m; });
    EXPECT_EQ(answer, "done");
    EXPECT_TRUE(bus.is_registered("Svc"));
}

TEST(MessageBusPubSub, RepeatedUnsubscribeDuringDispatchReturnsFalse) {
    MessageBus bus;
    MessageBus::SubscriptionId self;
    bool first = false, second = true;
    self = bus.subscribe("t", [&](const std::string&) {
        first = bus.unsubscribe(self);
        second = bus.unsubscribe(self); // node is retired but still alive
    });

    bus.publish("t", "m");
    EXPECT_TRUE(first);
    EXPECT_FALSE(second);
    EXPECT_EQ(bus.subscription_count(), 0u);
    EXPECT_EQ(bus.publish("t", "m"), 0u);
}
