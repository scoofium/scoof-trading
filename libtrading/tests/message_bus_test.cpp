#include <gtest/gtest.h>

#include <concepts>
#include <format>
#include <functional>
#include <memory>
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

        Bus::MessageHandler<std::string> handler(std::string tag) {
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

    const auto res = bus.send("Exec", std::string("m"));
    EXPECT_TRUE(res);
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
    static_cast<void>(bus.subscribe("data.quotes.BTC", r.handler("btc")));
    static_cast<void>(bus.subscribe("data.quotes.*", r.handler("all")));
    static_cast<void>(bus.subscribe("data.trades.*", r.handler("trades")));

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
    static_cast<void>(bus.subscribe("t", r.handler("low"), -1));
    static_cast<void>(bus.subscribe("t", r.handler("mid1")));
    static_cast<void>(bus.subscribe("t", r.handler("high"), 10));
    static_cast<void>(bus.subscribe("t", r.handler("mid2")));

    EXPECT_EQ(bus.publish("t", std::string("m")), 4u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"high:m", "mid1:m", "mid2:m", "low:m"}));
}

TEST(MessageBusPubSub, TiesKeepSubscriptionOrderWhenSlotsAreReused) {
    MessageBus bus;
    Recorder r;
    const auto first = bus.subscribe("t", r.handler("first"));
    static_cast<void>(bus.subscribe("t", r.handler("second")));
    EXPECT_TRUE(bus.unsubscribe(first));
    static_cast<void>(bus.subscribe("t", r.handler("third"))); // takes the slot "first" left, ahead of "second"

    EXPECT_EQ(bus.publish("t", std::string("m")), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"second:m", "third:m"}));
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
    static_cast<void>(bus.subscribe("t", r.handler("a")));
    static_cast<void>(bus.publish("t", std::string("1"))); // populates the cache
    static_cast<void>(bus.subscribe("*", r.handler("b")));
    static_cast<void>(bus.publish("t", std::string("2")));
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "a:2", "b:2"}));
}

TEST(MessageBusPubSub, UnsubscribeDuringPublishSkipsRemovedSubscriber) {
    MessageBus bus;
    Recorder r;
    MessageBus::SubscriptionId second; // assigned before any handler runs
    static_cast<void>(bus.subscribe("t", [&](const std::string&) { static_cast<void>(bus.unsubscribe(second)); }, 1));
    second = bus.subscribe("t", r.handler("second"));

    EXPECT_EQ(bus.publish("t", std::string("m")), 1u);
    EXPECT_TRUE(r.log.empty());
}

TEST(MessageBusPubSub, SubscribeDuringPublishTakesEffectNextPublish) {
    MessageBus bus;
    Recorder r;
    bool added = false;
    static_cast<void>(bus.subscribe("t", [&](const std::string&) {
        if (!added) {
            added = true;
            static_cast<void>(bus.subscribe("t", r.handler("late")));
        }
    }));

    static_cast<void>(bus.publish("t", std::string("1")));
    EXPECT_TRUE(r.log.empty());
    static_cast<void>(bus.publish("t", std::string("2")));
    EXPECT_EQ(r.log, std::vector<std::string>{"late:2"});
}

TEST(MessageBusPubSub, PatternsAreDistinctAndSorted) {
    MessageBus bus;
    Recorder r;
    static_cast<void>(bus.subscribe("b", r.handler("1")));
    static_cast<void>(bus.subscribe("a", r.handler("2")));
    static_cast<void>(bus.subscribe("b", r.handler("3")));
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

    static_cast<void>(bus.request("Svc", "a", [&](const std::string&) { ++calls; }));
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

TEST(MessageBusPubSub, SelfUnsubscribeDuringNestedPublishIsSafe) {
    MessageBus bus;
    Recorder r;
    MessageBus::SubscriptionId self;
    self = bus.subscribe("outer", [&](const std::string&) {
        static_cast<void>(bus.publish("inner", "x")); // nested publish must not purge nodes the outer one still uses
        static_cast<void>(bus.unsubscribe(self));
    });
    static_cast<void>(bus.subscribe("outer", r.handler("after")));
    static_cast<void>(bus.subscribe("inner", r.handler("inner")));

    EXPECT_EQ(bus.publish("outer", "m"), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"inner:x", "after:m"}));
    EXPECT_EQ(bus.subscription_count(), 2u);
    EXPECT_EQ(bus.publish("outer", "m"), 1u);
}

TEST(MessageBusPubSub, NestedPublishSeesSubscriberAddedMidPublish) {
    MessageBus bus;
    Recorder r;
    static_cast<void>(bus.subscribe("inner", r.handler("first")));
    static_cast<void>(bus.publish("inner", "warm")); // populate the cache the handler is about to invalidate
    r.log.clear();
    static_cast<void>(bus.subscribe("outer", [&](const std::string&) {
        static_cast<void>(bus.subscribe("inner", r.handler("second")));
        static_cast<void>(bus.publish("inner", "x"));
    }));

    static_cast<void>(bus.publish("outer", "m"));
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
    EXPECT_THROW(static_cast<void>(bus.publish("t", "m")), int);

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
    static_cast<void>(bus.request("Svc", "a", [&](const std::string& m) { answer = m; }));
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

    static_cast<void>(bus.publish("t", "m"));
    EXPECT_TRUE(first);
    EXPECT_FALSE(second);
    EXPECT_EQ(bus.subscription_count(), 0u);
    EXPECT_EQ(bus.publish("t", "m"), 0u);
}

namespace {
    struct Quote {
        std::string instrument;
        int px;
    };

    struct Trade {
        std::string instrument;
        int qty;
    };

    using TypedBus = scoof::MessageBus<Quote, Trade>;

    std::string describe(const Quote& q) {
        return std::format("quote:{}:{}", q.instrument, q.px);
    }

    std::string describe(const Trade& t) {
        return std::format("trade:{}:{}", t.instrument, t.qty);
    }

    /// Records "<tag>:<describe(message)>" for every message its handlers receive.
    struct TypedRecorder {
        std::vector<std::string> log;

        template<typename T>
        TypedBus::MessageHandler<T> handler(std::string tag) {
            return [this, tag = std::move(tag)](const T& m) {
                log.push_back(tag + ":" + describe(m));
            };
        }
    };
}

TEST(MessageBusTyped, HandlersTakeTheConcreteType) {
    static_assert(std::same_as<TypedBus::MessageHandler<Quote>, std::function<void(const Quote&)>>);
    static_assert(std::same_as<TypedBus::RequestHandler<Trade>, std::function<void(TypedBus::CorrelationId, const Trade&)>>);
    static_assert(std::same_as<TypedBus::Message, std::variant<Quote, Trade>>);
}

TEST(MessageBusTyped, DuplicateTypesAreDetected) {
    static_assert(scoof::detail::distinct_types<Quote, Trade>());
    static_assert(scoof::detail::distinct_types<Quote>());
    static_assert(!scoof::detail::distinct_types<Quote, Trade, Quote>());
    static_assert(!scoof::detail::distinct_types<int, int>());
}

TEST(MessageBusTyped, PublishReachesOnlySubscribersOfThatType) {
    TypedBus bus;
    TypedRecorder r;
    static_cast<void>(bus.subscribe<Quote>("*", r.handler<Quote>("quotes")));
    static_cast<void>(bus.subscribe<Trade>("*", r.handler<Trade>("trades")));

    EXPECT_EQ(bus.publish("t", Quote{"BTC", 1}), 1u);
    EXPECT_EQ(bus.publish("t", Trade{"BTC", 2}), 1u);
    EXPECT_EQ(bus.publish("t", Quote{"ETH", 3}), 1u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"quotes:quote:BTC:1", "trades:trade:BTC:2", "quotes:quote:ETH:3"}));
    EXPECT_EQ(bus.pub_count(), 3u);
}

TEST(MessageBusTyped, DeliveryNeedsMatchingTopicAndType) {
    TypedBus bus;
    TypedRecorder r;
    static_cast<void>(bus.subscribe<Quote>("quotes.*", r.handler<Quote>("quotes")));
    static_cast<void>(bus.subscribe<Trade>("trades.*", r.handler<Trade>("trades")));

    EXPECT_EQ(bus.publish("quotes.BTC", Trade{"BTC", 5}), 0u); // right topic, wrong type
    EXPECT_EQ(bus.publish("trades.BTC", Trade{"BTC", 6}), 1u);
    EXPECT_EQ(r.log, std::vector<std::string>{"trades:trade:BTC:6"});
    EXPECT_TRUE(bus.has_subscribers("quotes.BTC")); // by a subscriber of any type
    EXPECT_FALSE(bus.has_subscribers("bars.BTC"));
}

TEST(MessageBusTyped, PriorityAppliesWithinEachType) {
    TypedBus bus;
    TypedRecorder r;
    static_cast<void>(bus.subscribe<Quote>("t", r.handler<Quote>("low"), -1));
    static_cast<void>(bus.subscribe<Trade>("t", r.handler<Trade>("trade"), 5));
    static_cast<void>(bus.subscribe<Quote>("t", r.handler<Quote>("high"), 10));

    static_cast<void>(bus.publish("t", Quote{"BTC", 1}));
    EXPECT_EQ(r.log, (std::vector<std::string>{"high:quote:BTC:1", "low:quote:BTC:1"}));
}

TEST(MessageBusTyped, SameCallableMaySubscribeToEveryType) {
    TypedBus bus;
    std::vector<std::string> log;
    const auto any = [&](const auto& m) { log.push_back(describe(m)); };
    static_cast<void>(bus.subscribe<Quote>("t", any));
    static_cast<void>(bus.subscribe<Trade>("t", any));
    EXPECT_EQ(bus.subscription_count(), 2u);

    static_cast<void>(bus.publish("t", Quote{"BTC", 1}));
    static_cast<void>(bus.publish("t", Trade{"BTC", 2}));
    EXPECT_EQ(log, (std::vector<std::string>{"quote:BTC:1", "trade:BTC:2"}));
}

TEST(MessageBusTyped, ConcreteArgumentIsPassedByReference) {
    TypedBus bus;
    const Quote quote{"BTC", 1};
    std::vector<const Quote*> seen;
    static_cast<void>(bus.subscribe<Quote>("t", [&](const Quote& q) { seen.push_back(&q); }));
    static_cast<void>(bus.subscribe<Quote>("t", [&](const Quote& q) { seen.push_back(&q); }));

    static_cast<void>(bus.publish("t", quote));
    EXPECT_EQ(seen, (std::vector<const Quote*>{&quote, &quote})); // every subscriber gets the same object, uncopied
}

TEST(MessageBusTyped, VariantArgumentDispatchesToItsAlternative) {
    TypedBus bus;
    TypedRecorder r;
    const TypedBus::Message message(std::in_place_type<Trade>, "BTC", 4);
    const Trade* seen = nullptr;
    static_cast<void>(bus.subscribe<Quote>("t", r.handler<Quote>("quotes")));
    static_cast<void>(bus.subscribe<Trade>("t", [&](const Trade& t) { seen = &t; }));

    EXPECT_EQ(bus.publish("t", message), 1u);
    EXPECT_EQ(seen, &std::get<Trade>(message)); // the alternative itself, uncopied
    EXPECT_TRUE(r.log.empty());
    EXPECT_EQ(bus.pub_count(), 1u);
}

TEST(MessageBusTyped, ConvertingArgumentPicksTheExactAlternative) {
    scoof::MessageBus<int, long, std::string> bus;
    std::vector<std::string> log;
    static_cast<void>(bus.subscribe<int>("t", [&](const int v) { log.push_back(std::format("int:{}", v)); }));
    static_cast<void>(bus.subscribe<long>("t", [&](const long v) { log.push_back(std::format("long:{}", v)); }));
    static_cast<void>(bus.subscribe<std::string>("t", [&](const std::string& v) { log.push_back("string:" + v); }));

    static_cast<void>(bus.publish("t", 1));
    static_cast<void>(bus.publish("t", 2L));
    static_cast<void>(bus.publish("t", "text")); // const char* becomes std::string
    static_cast<void>(bus.publish("t", std::string("more")));
    EXPECT_EQ(log, (std::vector<std::string>{"int:1", "long:2", "string:text", "string:more"}));
}

TEST(MessageBusTyped, HandlerMayPublishAnotherType) {
    TypedBus bus;
    TypedRecorder r;
    static_cast<void>(bus.subscribe<Quote>("quotes", [&](const Quote& q) { static_cast<void>(bus.publish("trades", Trade{q.instrument, q.px})); }));
    static_cast<void>(bus.subscribe<Quote>("quotes", r.handler<Quote>("quote")));
    static_cast<void>(bus.subscribe<Trade>("trades", r.handler<Trade>("trade")));

    EXPECT_EQ(bus.publish("quotes", Quote{"BTC", 7}), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"trade:trade:BTC:7", "quote:quote:BTC:7"})); // nested publish runs first
}

TEST(MessageBusTyped, EndpointTakesOnlyItsType) {
    TypedBus bus;
    TypedRecorder r;
    ASSERT_TRUE(bus.register_endpoint<Quote>("Exec", r.handler<Quote>("exec")));
    EXPECT_FALSE(bus.register_endpoint<Trade>("Exec", r.handler<Trade>("other"))); // one endpoint, one type

    EXPECT_TRUE(bus.send("Exec", Quote{"BTC", 10}));
    EXPECT_FALSE(bus.send("Exec", Trade{"BTC", 11}));
    EXPECT_TRUE(bus.send("Exec", TypedBus::Message(Quote{"BTC", 12})));
    EXPECT_EQ(r.log, (std::vector<std::string>{"exec:quote:BTC:10", "exec:quote:BTC:12"}));
    EXPECT_EQ(bus.sent_count(), 2u);
}

TEST(MessageBusTyped, RequestAndResponseMayDifferInType) {
    TypedBus bus;
    const auto registered = bus.register_service<Quote>("Fill", [&](const TypedBus::CorrelationId id, const Quote& q) {
        EXPECT_TRUE(bus.response(id, Trade{q.instrument, q.px * 2}));
    });
    ASSERT_TRUE(registered);

    std::vector<std::string> answers;
    const auto id = bus.request<Trade>("Fill", Quote{"BTC", 21}, [&](const Trade& t) { answers.push_back(describe(t)); });
    ASSERT_TRUE(id.has_value());
    EXPECT_EQ(answers, std::vector<std::string>{"trade:BTC:42"});
    EXPECT_EQ(bus.pending_requests(), 0u);
}

TEST(MessageBusTyped, RequestOfAnotherTypeIsRejected) {
    TypedBus bus;
    bool served = false;
    ASSERT_TRUE(bus.register_service<Quote>("Fill", [&](TypedBus::CorrelationId, const Quote&) { served = true; }));

    EXPECT_FALSE(bus.request<Trade>("Fill", Trade{"BTC", 1}, [](const Trade&) {}).has_value());
    EXPECT_FALSE(served);
    EXPECT_EQ(bus.req_count(), 0u);
    EXPECT_EQ(bus.pending_requests(), 0u);
}

TEST(MessageBusTyped, ResponseOfAnotherTypeLeavesRequestPending) {
    TypedBus bus;
    std::optional<TypedBus::CorrelationId> pending;
    ASSERT_TRUE(bus.register_service<Quote>("Fill", [&](const TypedBus::CorrelationId id, const Quote&) { pending = id; }));
    std::vector<std::string> answers;
    ASSERT_TRUE(bus.request<Trade>("Fill", Quote{"BTC", 1}, [&](const Trade& t) { answers.push_back(describe(t)); }));
    ASSERT_TRUE(pending.has_value());

    EXPECT_FALSE(bus.response(*pending, Quote{"BTC", 2})); // the callback takes trades
    EXPECT_EQ(bus.pending_requests(), 1u);
    EXPECT_EQ(bus.res_count(), 0u);

    EXPECT_TRUE(bus.response(*pending, TypedBus::Message(Trade{"BTC", 3})));
    EXPECT_EQ(answers, std::vector<std::string>{"trade:BTC:3"});
    EXPECT_EQ(bus.pending_requests(), 0u);
}

TEST(MessageBusTyped, MoveOnlyMessagesAreSupported) {
    scoof::MessageBus<std::unique_ptr<int>, std::string> bus;
    int value = 0;
    static_cast<void>(bus.subscribe<std::unique_ptr<int>>("t", [&](const std::unique_ptr<int>& ptr) { value = *ptr; }));

    EXPECT_EQ(bus.publish("t", std::make_unique<int>(5)), 1u);
    EXPECT_EQ(value, 5);
}
