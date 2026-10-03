#include <gtest/gtest.h>

#include <concepts>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "../lib/bus/MessageBus.h"

using Bus = scoof::MessageBus<std::string>;
using MessageBus = Bus;
using scoof::Endpoint;
using scoof::Topic;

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

TEST(MessageBusType, IsNeitherCopiedNorMoved) {
    // Subscriptions, Responders and handles point at it.
    static_assert(!std::is_copy_constructible_v<Bus>);
    static_assert(!std::is_move_constructible_v<Bus>);
}

// ---- Endpoints ----------------------------------------------------------------------------------

TEST(MessageBusEndpoint, SendDeliversToHandler) {
    MessageBus bus;
    Recorder r;
    EXPECT_TRUE(bus.register_endpoint("Exec", r.handler("exec")));
    EXPECT_TRUE(bus.is_registered("Exec"));

    EXPECT_TRUE(bus.send("Exec", std::string("order")));
    EXPECT_EQ(r.log, std::vector<std::string>{"exec:order"});
    EXPECT_EQ(bus.stats().sent, 1u);
}

TEST(MessageBusEndpoint, SendToUnknownEndpointFails) {
    MessageBus bus;
    EXPECT_FALSE(bus.send("Nope", std::string("x")));
    EXPECT_EQ(bus.stats().sent, 0u);
}

TEST(MessageBusEndpoint, DuplicateRegistrationRejectedAndKeepsOriginal) {
    MessageBus bus;
    Recorder r;
    EXPECT_TRUE(bus.register_endpoint("Exec", r.handler("first")));
    EXPECT_FALSE(bus.register_endpoint("Exec", r.handler("second")));

    EXPECT_TRUE(bus.send("Exec", std::string("m")));
    EXPECT_EQ(r.log, std::vector<std::string>{"first:m"});
}

TEST(MessageBusEndpoint, Deregister) {
    MessageBus bus;
    Recorder r;
    EXPECT_TRUE(bus.register_endpoint("B", r.handler("b")));
    EXPECT_FALSE(bus.register_endpoint("B", r.handler("b")));
    EXPECT_TRUE(bus.register_endpoint("A", r.handler("a")));

    EXPECT_TRUE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.deregister_endpoint("A"));
    EXPECT_FALSE(bus.is_registered("A"));
    EXPECT_FALSE(bus.send("A", std::string("x")));
}

TEST(MessageBusEndpoint, HandlerMayDeregisterItself) {
    MessageBus bus;
    int calls = 0;
    EXPECT_TRUE(bus.register_endpoint("Once", [&](const std::string&) {
        ++calls;
        EXPECT_TRUE(bus.deregister_endpoint("Once"));
    }));

    EXPECT_TRUE(bus.send("Once", "x"));
    EXPECT_FALSE(bus.send("Once", "x"));
    EXPECT_EQ(calls, 1);
}

TEST(MessageBusEndpoint, LookupsAcceptStringView) {
    MessageBus bus;
    EXPECT_TRUE(bus.register_endpoint("Exec", [](const std::string&) {}));
    constexpr std::string_view name = "Exec";
    EXPECT_TRUE(bus.is_registered(name));
    EXPECT_TRUE(bus.send(name, "x"));
    EXPECT_TRUE(bus.deregister_endpoint(name));
}

TEST(MessageBusEndpoint, HandleSendsLikeTheName) {
    MessageBus bus;
    Recorder r;
    ASSERT_TRUE(bus.register_endpoint("Exec", r.handler("exec")));
    const Endpoint<std::string> exec("Exec");

    EXPECT_TRUE(bus.send(exec, "a"));
    EXPECT_TRUE(bus.send(exec, "b"));
    EXPECT_EQ(exec.name(), "Exec");
    EXPECT_EQ(r.log, (std::vector<std::string>{"exec:a", "exec:b"}));
    EXPECT_EQ(bus.stats().sent, 2u);
}

TEST(MessageBusEndpoint, HandleFollowsRegistrationChanges) {
    MessageBus bus;
    Recorder r;
    const Endpoint<std::string> exec("Exec");
    EXPECT_FALSE(bus.send(exec, "early")); // nothing there yet

    ASSERT_TRUE(bus.register_endpoint("Exec", r.handler("first")));
    EXPECT_TRUE(bus.send(exec, "1"));

    ASSERT_TRUE(bus.deregister_endpoint("Exec"));
    EXPECT_FALSE(bus.send(exec, "gone"));

    ASSERT_TRUE(bus.register_endpoint("Exec", r.handler("second")));
    EXPECT_TRUE(bus.send(exec, "2"));
    EXPECT_EQ(r.log, (std::vector<std::string>{"first:1", "second:2"}));
}

TEST(MessageBusEndpoint, HandlerMayDeregisterItselfThroughAHandle) {
    MessageBus bus;
    int calls = 0;
    ASSERT_TRUE(bus.register_endpoint("Once", [&](const std::string&) {
        ++calls;
        EXPECT_TRUE(bus.deregister_endpoint("Once"));
    }));
    const Endpoint<std::string> once("Once");

    EXPECT_TRUE(bus.send(once, "x"));
    EXPECT_FALSE(bus.send(once, "x"));
    EXPECT_EQ(calls, 1);
}

// ---- Subscriptions ------------------------------------------------------------------------------

TEST(MessageBusPubSub, PublishReachesMatchingSubscribersOnly) {
    MessageBus bus;
    Recorder r;
    const auto btc = bus.subscribe("data.quotes.BTC", r.handler("btc"));
    const auto all = bus.subscribe("data.quotes.*", r.handler("all"));
    const auto trades = bus.subscribe("data.trades.*", r.handler("trades"));

    EXPECT_EQ(bus.publish("data.quotes.BTC", std::string("q")), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"btc:q", "all:q"}));
    EXPECT_EQ(bus.stats().published, 1u);
}

TEST(MessageBusPubSub, PublishWithoutSubscribersIsNoOp) {
    MessageBus bus;
    EXPECT_EQ(bus.publish("nobody", std::string("x")), 0u);
    EXPECT_EQ(bus.stats().published, 1u);
}

TEST(MessageBusPubSub, HigherPriorityRunsFirstTiesInSubscriptionOrder) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("t", r.handler("low"), -1).release();
    bus.subscribe("t", r.handler("mid1")).release();
    bus.subscribe("t", r.handler("high"), 10).release();
    bus.subscribe("t", r.handler("mid2")).release();

    EXPECT_EQ(bus.publish("t", std::string("m")), 4u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"high:m", "mid1:m", "mid2:m", "low:m"}));
}

TEST(MessageBusPubSub, TiesKeepSubscriptionOrderWhenSlotsAreReused) {
    MessageBus bus;
    Recorder r;
    auto first = bus.subscribe("t", r.handler("first"));
    bus.subscribe("t", r.handler("second")).release();
    first.unsubscribe();
    bus.subscribe("t", r.handler("third")).release(); // takes the slot "first" left, ahead of "second"

    EXPECT_EQ(bus.publish("t", std::string("m")), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"second:m", "third:m"}));
}

TEST(MessageBusPubSub, DestroyingTheSubscriptionUnsubscribes) {
    MessageBus bus;
    Recorder r;
    {
        const auto sub = bus.subscribe("t", r.handler("a"));
        EXPECT_TRUE(sub);
        EXPECT_TRUE(bus.has_subscribers("t"));
        EXPECT_EQ(bus.stats().subscriptions, 1u);
    }
    EXPECT_FALSE(bus.has_subscribers("t"));
    EXPECT_EQ(bus.stats().subscriptions, 0u);
    EXPECT_EQ(bus.publish("t", std::string("m")), 0u);
    EXPECT_TRUE(r.log.empty());
}

TEST(MessageBusPubSub, DiscardingTheSubscriptionEndsItAtOnce) {
    MessageBus bus;
    Recorder r;
    static_cast<void>(bus.subscribe("t", r.handler("a"))); // [[nodiscard]] warns about exactly this
    EXPECT_EQ(bus.stats().subscriptions, 0u);
    EXPECT_EQ(bus.publish("t", std::string("m")), 0u);
}

TEST(MessageBusPubSub, UnsubscribeEndsItAndIsIdempotent) {
    MessageBus bus;
    Recorder r;
    auto sub = bus.subscribe("t", r.handler("a"));
    sub.unsubscribe();
    EXPECT_FALSE(sub);
    sub.unsubscribe(); // nothing left to end
    EXPECT_EQ(bus.stats().subscriptions, 0u);
    EXPECT_EQ(bus.publish("t", std::string("m")), 0u);
}

TEST(MessageBusPubSub, ReleaseKeepsTheSubscription) {
    MessageBus bus;
    Recorder r;
    {
        auto sub = bus.subscribe("t", r.handler("kept"));
        sub.release();
        EXPECT_FALSE(sub);
    }
    EXPECT_EQ(bus.publish("t", std::string("m")), 1u);
    EXPECT_EQ(r.log, std::vector<std::string>{"kept:m"});
}

TEST(MessageBusPubSub, SubscriptionMovesWithItsOwner) {
    MessageBus bus;
    Recorder r;
    MessageBus::Subscription outer;
    EXPECT_FALSE(outer);
    {
        auto inner = bus.subscribe("t", r.handler("a"));
        outer = std::move(inner);
        EXPECT_FALSE(inner); // NOLINT(bugprone-use-after-move): documented state
    }
    EXPECT_EQ(bus.publish("t", std::string("1")), 1u); // inner's destruction ended nothing

    outer = bus.subscribe("t", r.handler("b")); // assigning ends what it held
    EXPECT_EQ(bus.publish("t", std::string("2")), 1u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "b:2"}));
}

TEST(MessageBusPubSub, HandlersMayOwnMoveOnlyState) {
    MessageBus bus;
    int seen = 0;
    auto sub = bus.subscribe("t", [&seen, owned = std::make_unique<int>(41)](const std::string&) { seen = *owned + 1; });
    bus.publish("t", std::string("m"));
    EXPECT_EQ(seen, 42);
}

TEST(MessageBusPubSub, SubscribeUpdatesCachedTopicsInPlace) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("t", r.handler("a")).release();
    bus.publish("t", std::string("1")); // caches "t"
    bus.subscribe("*", r.handler("b"), 5).release();
    bus.subscribe("other", r.handler("c")).release();
    bus.publish("t", std::string("2"));
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "b:2", "a:2"})); // in priority order
}

TEST(MessageBusPubSub, UnsubscribeUpdatesCachedTopicsInPlace) {
    MessageBus bus;
    Recorder r;
    auto a = bus.subscribe("t*", r.handler("a"));
    bus.subscribe("t", r.handler("b")).release();
    bus.publish("t", std::string("1"));
    bus.publish("tx", std::string("1"));
    a.unsubscribe();
    bus.publish("t", std::string("2"));
    bus.publish("tx", std::string("2"));
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "b:1", "a:1", "b:2"}));
}

TEST(MessageBusPubSub, UnsubscribeDuringPublishSkipsRemovedSubscriber) {
    MessageBus bus;
    Recorder r;
    MessageBus::Subscription second; // assigned before any handler runs
    bus.subscribe("t", [&](const std::string&) { second.unsubscribe(); }, 1).release();
    second = bus.subscribe("t", r.handler("second"));

    EXPECT_EQ(bus.publish("t", std::string("m")), 1u);
    EXPECT_TRUE(r.log.empty());
    EXPECT_EQ(bus.stats().subscriptions, 1u);
}

TEST(MessageBusPubSub, SubscribeDuringPublishTakesEffectNextPublish) {
    MessageBus bus;
    Recorder r;
    MessageBus::Subscription late;
    bus.subscribe("t", [&](const std::string&) {
        if (!late) {
            late = bus.subscribe("t", r.handler("late"));
        }
    }).release();

    bus.publish("t", std::string("1"));
    EXPECT_TRUE(r.log.empty());
    bus.publish("t", std::string("2"));
    EXPECT_EQ(r.log, std::vector<std::string>{"late:2"});
}

TEST(MessageBusPubSub, SelfUnsubscribeDuringNestedPublishIsSafe) {
    MessageBus bus;
    Recorder r;
    MessageBus::Subscription self;
    self = bus.subscribe("outer", [&](const std::string&) {
        bus.publish("inner", "x"); // nested publish must not purge records the outer one still uses
        self.unsubscribe();
    });
    bus.subscribe("outer", r.handler("after")).release();
    bus.subscribe("inner", r.handler("inner")).release();

    EXPECT_EQ(bus.publish("outer", "m"), 2u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"inner:x", "after:m"}));
    EXPECT_EQ(bus.stats().subscriptions, 2u);
    EXPECT_EQ(bus.publish("outer", "m"), 1u);
}

TEST(MessageBusPubSub, DestroyingTheSubscriptionFromItsOwnHandlerIsSafe) {
    MessageBus bus;
    std::optional<MessageBus::Subscription> self;
    int calls = 0;
    self = bus.subscribe("t", [&](const std::string&) {
        ++calls;
        self.reset(); // destroys the guard, not the handler that is running
    });

    EXPECT_EQ(bus.publish("t", "m"), 1u);
    EXPECT_EQ(bus.publish("t", "m"), 0u);
    EXPECT_EQ(calls, 1);
}

TEST(MessageBusPubSub, NestedPublishSeesSubscriberAddedMidPublish) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("inner", r.handler("first")).release();
    bus.publish("inner", "warm"); // populate the cache the handler is about to invalidate
    r.log.clear();
    MessageBus::Subscription second;
    bus.subscribe("outer", [&](const std::string&) {
        second = bus.subscribe("inner", r.handler("second"));
        bus.publish("inner", "x");
    }).release();

    bus.publish("outer", "m");
    EXPECT_EQ(r.log, (std::vector<std::string>{"first:x", "second:x"}));
}

TEST(MessageBusPubSub, ThrowingHandlerDoesNotBreakLaterCleanup) {
    MessageBus bus;
    auto self = bus.subscribe("t", [&](const std::string&) { throw 1; });
    EXPECT_THROW(bus.publish("t", "m"), int);

    self.unsubscribe(); // depth was restored, so the record is erased right away
    EXPECT_EQ(bus.stats().subscriptions, 0u);
    EXPECT_EQ(bus.publish("t", "m"), 0u);
}

TEST(MessageBusPubSub, PatternsAreDistinctAndSorted) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("b", r.handler("1")).release();
    bus.subscribe("a", r.handler("2")).release();
    bus.subscribe("b", r.handler("3")).release();
    EXPECT_EQ(bus.patterns(), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(bus.stats().subscriptions, 3u);
}

TEST(MessageBusPubSub, EmptyHandlersAreRejected) {
    MessageBus bus;
    const auto sub = bus.subscribe("t", nullptr);
    EXPECT_FALSE(sub);
    EXPECT_EQ(bus.stats().subscriptions, 0u);
    EXPECT_EQ(bus.publish("t", std::string("m")), 0u); // nothing empty is called

    EXPECT_FALSE(bus.register_endpoint("Exec", nullptr));
    EXPECT_FALSE(bus.is_registered("Exec"));
    EXPECT_FALSE(bus.register_service("Svc", nullptr));
    EXPECT_FALSE(bus.is_registered("Svc"));
}

TEST(MessageBusPubSub, RandomOperationsMatchAReference) {
    // Subscriptions come and go while topics stay cached, so the cache is updated in place,
    // through the prefix index. Every publish is checked against deliveries worked out afresh.
    const std::vector<std::string> patterns = {"*", "", "a*", "a.*", "a.b", "a.?", "?.b", "*b", "a.b*", "b.*", "??", "*.*", "a?b"};
    const std::vector<std::string> topics = {"a.b", "a.c", "b.b", "ab", "a.", "b", "", "a.bb", "axb"};
    struct Reference {
        std::string pattern;
        int priority;
        int id;
    };

    std::mt19937 rng(20261003);
    MessageBus bus;
    std::vector<std::pair<Reference, MessageBus::Subscription>> live; // in subscription order
    std::vector<Topic<std::string>> handles;
    for (const auto& topic: topics) {
        handles.emplace_back(topic);
    }
    std::vector<int> delivered;
    int next_id = 0;

    for (int step = 0; step < 20'000; ++step) {
        const auto choice = rng() % 10;
        if (choice < 3) {
            const auto& pattern = patterns[rng() % patterns.size()];
            const int priority = static_cast<int>(rng() % 3);
            const int id = next_id++;
            live.emplace_back(Reference{pattern, priority, id}, bus.subscribe(pattern, [&delivered, id](const std::string&) { delivered.push_back(id); }, priority));
        } else if (choice < 5 && !live.empty()) {
            live.erase(live.begin() + static_cast<std::ptrdiff_t>(rng() % live.size())); // the guard unsubscribes
        } else {
            const auto t = rng() % topics.size();
            std::vector<Reference> expected;
            for (const auto& [reference, guard]: live) {
                if (MessageBus::matches(reference.pattern, topics[t])) {
                    expected.push_back(reference);
                }
            }
            std::ranges::stable_sort(expected, [](const Reference& a, const Reference& b) { return a.priority > b.priority; });
            std::vector<int> expected_ids;
            for (const auto& reference: expected) {
                expected_ids.push_back(reference.id);
            }

            delivered.clear();
            if (rng() % 2 == 0) {
                bus.publish(topics[t], std::string("m"));
            } else {
                bus.publish(handles[t], "m");
            }
            ASSERT_EQ(delivered, expected_ids) << "step " << step << ", topic \"" << topics[t] << "\"";
        }
    }
    EXPECT_EQ(bus.stats().subscriptions, live.size());
}

// ---- Topic handles ------------------------------------------------------------------------------

TEST(MessageBusTopic, HandlePublishesLikeTheName) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("data.*", r.handler("all")).release();
    const Topic<std::string> topic("data.quotes");

    EXPECT_EQ(bus.publish(topic, "a"), 1u);
    EXPECT_EQ(bus.publish(topic, "b"), 1u);
    EXPECT_EQ(bus.publish("data.quotes", std::string("c")), 1u);
    EXPECT_EQ(topic.name(), "data.quotes");
    EXPECT_EQ(r.log, (std::vector<std::string>{"all:a", "all:b", "all:c"}));
    EXPECT_EQ(bus.stats().published, 3u);
}

TEST(MessageBusTopic, HandleSeesSubscriptionsMadeAfterItResolved) {
    MessageBus bus;
    Recorder r;
    const Topic<std::string> topic("t");
    EXPECT_EQ(bus.publish(topic, "0"), 0u);

    auto a = bus.subscribe("t", r.handler("a"));
    EXPECT_EQ(bus.publish(topic, "1"), 1u);
    auto b = bus.subscribe("*", r.handler("b"), 1);
    EXPECT_EQ(bus.publish(topic, "2"), 2u);
    a.unsubscribe();
    EXPECT_EQ(bus.publish(topic, "3"), 1u);
    b.unsubscribe();
    EXPECT_EQ(bus.publish(topic, "4"), 0u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "b:2", "a:2", "b:3"}));
}

TEST(MessageBusTopic, HandleSeesChangesMadeDuringAPublish) {
    MessageBus bus;
    Recorder r;
    const Topic<std::string> topic("t");
    MessageBus::Subscription late;
    bus.subscribe("t", [&](const std::string&) {
        if (!late) {
            late = bus.subscribe("t", r.handler("late")); // retires the cache mid-publish
        }
    }).release();

    bus.publish(topic, "1");
    bus.publish(topic, "2");
    EXPECT_EQ(r.log, std::vector<std::string>{"late:2"});
}

TEST(MessageBusTopic, HandleSurvivesTheCacheStartingOver) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("keep", r.handler("keep")).release();
    const Topic<std::string> topic("keep");
    bus.publish(topic, "before");
    for (int i = 0; i < 10'000; ++i) { // well past the cache limit, so it starts over
        bus.publish("noise." + std::to_string(i), std::string("x"));
    }
    bus.publish(topic, "after");
    EXPECT_EQ(r.log, (std::vector<std::string>{"keep:before", "keep:after"}));
}

TEST(MessageBusTopic, OneHandleServesTwoBuses) {
    MessageBus first;
    MessageBus second;
    Recorder r;
    first.subscribe("t", r.handler("first")).release();
    second.subscribe("t", r.handler("second")).release();
    const Topic<std::string> topic("t");

    first.publish(topic, "1");
    second.publish(topic, "2");
    first.publish(topic, "3");
    EXPECT_EQ(r.log, (std::vector<std::string>{"first:1", "second:2", "first:3"}));
}

TEST(MessageBusTopic, HandleIsNotFooledByANewBusAtTheSameAddress) {
    std::optional<MessageBus> bus(std::in_place);
    Recorder r;
    bus->subscribe("t", r.handler("old")).release();
    const Topic<std::string> topic("t");
    bus->publish(topic, "1");

    bus.reset();
    bus.emplace(); // the same storage, so the same address
    bus->subscribe("t", r.handler("new")).release();
    bus->publish(topic, "2");
    EXPECT_EQ(r.log, (std::vector<std::string>{"old:1", "new:2"}));
}

TEST(MessageBusTopic, CopiesOfAHandleWorkAlike) {
    MessageBus bus;
    Recorder r;
    bus.subscribe("t", r.handler("a")).release();
    const Topic<std::string> original("t");
    bus.publish(original, "1");
    const Topic<std::string> copy = original; // NOLINT(performance-unnecessary-copy-initialization)
    bus.publish(copy, "2");
    EXPECT_EQ(r.log, (std::vector<std::string>{"a:1", "a:2"}));
}

// ---- Requests -----------------------------------------------------------------------------------

TEST(MessageBusRequestResponse, RoundTrip) {
    MessageBus bus;
    std::string answer;
    ASSERT_TRUE(bus.register_service("Svc", [&](const std::string& req, MessageBus::Responder<std::string> reply) {
        EXPECT_EQ(req, "ping");
        EXPECT_TRUE(reply("pong"));
    }));
    EXPECT_TRUE(bus.request("Svc", "ping", [&](const std::string& m) { answer = m; }));

    EXPECT_EQ(answer, "pong");
    const auto stats = bus.stats();
    EXPECT_EQ(stats.pending_requests, 0u);
    EXPECT_EQ(stats.requests, 1u);
    EXPECT_EQ(stats.responses, 1u);
}

TEST(MessageBusRequestResponse, DeferredResponse) {
    MessageBus bus;
    std::optional<MessageBus::Responder<std::string>> pending;
    int calls = 0;
    ASSERT_TRUE(bus.register_service("Svc", [&](const std::string&, MessageBus::Responder<std::string> reply) {
        pending.emplace(std::move(reply));
    }));

    ASSERT_TRUE(bus.request("Svc", "a", [&](const std::string&) { ++calls; }));
    ASSERT_TRUE(pending.has_value());
    EXPECT_TRUE(*pending);
    EXPECT_EQ(bus.stats().pending_requests, 1u);
    EXPECT_EQ(calls, 0);

    EXPECT_TRUE((*pending)("b"));
    EXPECT_FALSE(*pending);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(bus.stats().pending_requests, 0u);
}

TEST(MessageBusRequestResponse, RepeatedResponseReturnsFalse) {
    MessageBus bus;
    int calls = 0;
    bool first = false, second = true;
    ASSERT_TRUE(bus.register_service("Svc", [&](const std::string&, MessageBus::Responder<std::string> reply) {
        first = reply("b");
        second = reply("b");
    }));

    ASSERT_TRUE(bus.request("Svc", "a", [&](const std::string&) { ++calls; }));
    EXPECT_TRUE(first);
    EXPECT_FALSE(second);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(bus.stats().responses, 1u);
}

TEST(MessageBusRequestResponse, DroppedResponderEndsTheRequest) {
    MessageBus bus;
    int calls = 0;
    ASSERT_TRUE(bus.register_service("Svc", [](const std::string&, MessageBus::Responder<std::string>) {}));
    ASSERT_TRUE(bus.request("Svc", "a", [&](const std::string&) { ++calls; }));

    const auto stats = bus.stats();
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(stats.pending_requests, 0u);
    EXPECT_EQ(stats.unanswered, 1u);
    EXPECT_EQ(stats.responses, 0u);
}

TEST(MessageBusRequestResponse, ThrowingServiceDropsTheRequest) {
    MessageBus bus;
    ASSERT_TRUE(bus.register_service("Svc", [](const std::string&, MessageBus::Responder<std::string>) { throw 1; }));
    EXPECT_THROW(static_cast<void>(bus.request("Svc", "a", [](const std::string&) {})), int);
    EXPECT_EQ(bus.stats().pending_requests, 0u);
    EXPECT_EQ(bus.stats().unanswered, 1u);
}

TEST(MessageBusRequestResponse, EmptyCallbackIgnoresTheAnswer) {
    MessageBus bus;
    ASSERT_TRUE(bus.register_service("Svc", [](const std::string&, MessageBus::Responder<std::string> reply) { EXPECT_TRUE(reply("x")); }));
    EXPECT_TRUE(bus.request("Svc", "a", nullptr));
    EXPECT_EQ(bus.stats().responses, 1u);
    EXPECT_EQ(bus.stats().pending_requests, 0u);
}

TEST(MessageBusRequestResponse, UnknownServiceFails) {
    MessageBus bus;
    ASSERT_TRUE(bus.register_endpoint("Plain", [](const std::string&) {}));
    EXPECT_FALSE(bus.request("Nope", "a", [](const std::string&) {}));
    EXPECT_FALSE(bus.request("Plain", "a", [](const std::string&) {})); // not a service
    EXPECT_EQ(bus.stats().pending_requests, 0u);
    EXPECT_EQ(bus.stats().requests, 0u);
}

TEST(MessageBusRequestResponse, PendingRequestsAreAnsweredIndependently) {
    MessageBus bus;
    std::vector<MessageBus::Responder<std::string>> pending;
    ASSERT_TRUE(bus.register_service("Svc", [&](const std::string&, MessageBus::Responder<std::string> reply) {
        pending.push_back(std::move(reply));
    }));
    std::vector<std::string> answers;
    for (const char* tag: {"a", "b", "c"}) {
        ASSERT_TRUE(bus.request("Svc", "q", [&answers, tag](const std::string& m) { answers.push_back(std::string(tag) + m); }));
    }
    EXPECT_EQ(bus.stats().pending_requests, 3u);

    EXPECT_TRUE(pending[2]("3"));
    EXPECT_TRUE(pending[0]("1"));
    pending.erase(pending.begin() + 1); // "b" goes unanswered
    EXPECT_EQ(answers, (std::vector<std::string>{"c3", "a1"}));
    EXPECT_EQ(bus.stats().pending_requests, 0u);
    EXPECT_EQ(bus.stats().unanswered, 1u);
}

TEST(MessageBusRequestResponse, CallbackMayRequestAgain) {
    MessageBus bus;
    ASSERT_TRUE(bus.register_service("Echo", [](const std::string& req, MessageBus::Responder<std::string> reply) { reply(req); }));
    std::vector<std::string> answers;
    ASSERT_TRUE(bus.request("Echo", "1", [&](const std::string& m) {
        answers.push_back(m);
        EXPECT_TRUE(bus.request("Echo", "2", [&](const std::string& n) { answers.push_back(n); }));
    }));
    EXPECT_EQ(answers, (std::vector<std::string>{"1", "2"}));
    EXPECT_EQ(bus.stats().pending_requests, 0u);
}

TEST(MessageBusRequestResponse, ServiceMayDeregisterItselfAndReregister) {
    MessageBus bus;
    std::string answer;
    ASSERT_TRUE(bus.register_service("Svc", [&](const std::string&, MessageBus::Responder<std::string> reply) {
        EXPECT_TRUE(bus.deregister_service("Svc"));
        EXPECT_TRUE(bus.register_service("Svc", [](const std::string&, MessageBus::Responder<std::string>) {}));
        reply("done"); // still running from the retired node
    }));

    ASSERT_TRUE(bus.request("Svc", "a", [&](const std::string& m) { answer = m; }));
    EXPECT_EQ(answer, "done");
    EXPECT_TRUE(bus.is_registered("Svc"));
}

// ---- Typed buses --------------------------------------------------------------------------------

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
    static_assert(std::same_as<TypedBus::MessageHandler<Quote>, std::move_only_function<void(const Quote&)>>);
    static_assert(std::same_as<TypedBus::ServiceHandler<Quote, Trade>, std::move_only_function<void(const Quote&, TypedBus::Responder<Trade>)>>);
    static_assert(std::same_as<TypedBus::Message, std::variant<Quote, Trade>>);
}

namespace {
    template<typename B, typename Handle, typename M>
    concept PublishesThrough = requires(B& bus, const Handle& handle, const M& message) { bus.publish(handle, message); };

    template<typename B, typename Handle, typename M>
    concept SendsThrough = requires(B& bus, const Handle& handle, const M& message) { bus.send(handle, message); };
}

TEST(MessageBusTyped, HandlesTakeOnlyTheirType) {
    // A message of another type does not compile, rather than failing at run time.
    static_assert(PublishesThrough<TypedBus, Topic<Quote>, Quote>);
    static_assert(!PublishesThrough<TypedBus, Topic<Quote>, Trade>);
    static_assert(SendsThrough<TypedBus, Endpoint<Quote>, Quote>);
    static_assert(!SendsThrough<TypedBus, Endpoint<Quote>, Trade>);
    static_assert(std::is_invocable_v<TypedBus::Responder<Trade>&, const Trade&>);
    static_assert(!std::is_invocable_v<TypedBus::Responder<Trade>&, const Quote&>);
}

TEST(MessageBusTyped, DuplicateTypesAreDetected) {
    static_assert(scoof::distinct_types<Quote, Trade>());
    static_assert(scoof::distinct_types<Quote>());
    static_assert(!scoof::distinct_types<Quote, Trade, Quote>());
    static_assert(!scoof::distinct_types<int, int>());
}

TEST(MessageBusTyped, PublishReachesOnlySubscribersOfThatType) {
    TypedBus bus;
    TypedRecorder r;
    bus.subscribe<Quote>("*", r.handler<Quote>("quotes")).release();
    bus.subscribe<Trade>("*", r.handler<Trade>("trades")).release();

    EXPECT_EQ(bus.publish("t", Quote{"BTC", 1}), 1u);
    EXPECT_EQ(bus.publish("t", Trade{"BTC", 2}), 1u);
    EXPECT_EQ(bus.publish("t", Quote{"ETH", 3}), 1u);
    EXPECT_EQ(r.log, (std::vector<std::string>{"quotes:quote:BTC:1", "trades:trade:BTC:2", "quotes:quote:ETH:3"}));
    EXPECT_EQ(bus.stats().published, 3u);
}

TEST(MessageBusTyped, DeliveryNeedsMatchingTopicAndType) {
    TypedBus bus;
    TypedRecorder r;
    bus.subscribe<Quote>("quotes.*", r.handler<Quote>("quotes")).release();
    bus.subscribe<Trade>("trades.*", r.handler<Trade>("trades")).release();

    EXPECT_EQ(bus.publish("quotes.BTC", Trade{"BTC", 5}), 0u); // right topic, wrong type
    EXPECT_EQ(bus.publish("trades.BTC", Trade{"BTC", 6}), 1u);
    EXPECT_EQ(r.log, std::vector<std::string>{"trades:trade:BTC:6"});
    EXPECT_TRUE(bus.has_subscribers("quotes.BTC")); // by a subscriber of any type
    EXPECT_FALSE(bus.has_subscribers("bars.BTC"));
    EXPECT_TRUE(bus.has_subscribers(Topic<Quote>("quotes.BTC"))); // by a subscriber of that type
    EXPECT_FALSE(bus.has_subscribers(Topic<Trade>("quotes.BTC")));
}

TEST(MessageBusTyped, PriorityAppliesWithinEachType) {
    TypedBus bus;
    TypedRecorder r;
    bus.subscribe<Quote>("t", r.handler<Quote>("low"), -1).release();
    bus.subscribe<Trade>("t", r.handler<Trade>("trade"), 5).release();
    bus.subscribe<Quote>("t", r.handler<Quote>("high"), 10).release();

    bus.publish("t", Quote{"BTC", 1});
    EXPECT_EQ(r.log, (std::vector<std::string>{"high:quote:BTC:1", "low:quote:BTC:1"}));
}

TEST(MessageBusTyped, SameCallableMaySubscribeToEveryType) {
    TypedBus bus;
    std::vector<std::string> log;
    const auto any = [&](const auto& m) { log.push_back(describe(m)); };
    auto quotes = bus.subscribe<Quote>("t", any);
    auto trades = bus.subscribe<Trade>("t", any);
    EXPECT_EQ(bus.stats().subscriptions, 2u);

    bus.publish("t", Quote{"BTC", 1});
    bus.publish("t", Trade{"BTC", 2});
    EXPECT_EQ(log, (std::vector<std::string>{"quote:BTC:1", "trade:BTC:2"}));
}

TEST(MessageBusTyped, ConcreteArgumentIsPassedByReference) {
    TypedBus bus;
    const Quote quote{"BTC", 1};
    std::vector<const Quote*> seen;
    auto a = bus.subscribe<Quote>("t", [&](const Quote& q) { seen.push_back(&q); });
    auto b = bus.subscribe<Quote>("t", [&](const Quote& q) { seen.push_back(&q); });

    bus.publish("t", quote);
    bus.publish(Topic<Quote>("t"), quote);
    EXPECT_EQ(seen, (std::vector<const Quote*>{&quote, &quote, &quote, &quote})); // never copied
}

TEST(MessageBusTyped, VariantArgumentDispatchesToItsAlternative) {
    TypedBus bus;
    TypedRecorder r;
    const TypedBus::Message message(std::in_place_type<Trade>, "BTC", 4);
    const Trade* seen = nullptr;
    auto quotes = bus.subscribe<Quote>("t", r.handler<Quote>("quotes"));
    auto trades = bus.subscribe<Trade>("t", [&](const Trade& t) { seen = &t; });

    EXPECT_EQ(bus.publish("t", message), 1u);
    EXPECT_EQ(seen, &std::get<Trade>(message)); // the alternative itself, uncopied
    EXPECT_TRUE(r.log.empty());
    EXPECT_EQ(bus.stats().published, 1u);
}

TEST(MessageBusTyped, ConvertingArgumentPicksTheExactAlternative) {
    scoof::MessageBus<int, long, std::string> bus;
    std::vector<std::string> log;
    bus.subscribe<int>("t", [&](const int v) { log.push_back(std::format("int:{}", v)); }).release();
    bus.subscribe<long>("t", [&](const long v) { log.push_back(std::format("long:{}", v)); }).release();
    bus.subscribe<std::string>("t", [&](const std::string& v) { log.push_back("string:" + v); }).release();

    bus.publish("t", 1);
    bus.publish("t", 2L);
    bus.publish("t", "text"); // const char* becomes std::string
    bus.publish("t", std::string("more"));
    bus.publish(Topic<std::string>("t"), "handle"); // the handle's type converts the argument
    EXPECT_EQ(log, (std::vector<std::string>{"int:1", "long:2", "string:text", "string:more", "string:handle"}));
}

TEST(MessageBusTyped, HandlerMayPublishAnotherType) {
    TypedBus bus;
    TypedRecorder r;
    const Topic<Trade> trades("trades");
    bus.subscribe<Quote>("quotes", [&](const Quote& q) { bus.publish(trades, Trade{q.instrument, q.px}); }).release();
    bus.subscribe<Quote>("quotes", r.handler<Quote>("quote")).release();
    bus.subscribe<Trade>("trades", r.handler<Trade>("trade")).release();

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
    EXPECT_FALSE(bus.send(Endpoint<Trade>("Exec"), Trade{"BTC", 13})); // registered for quotes
    EXPECT_EQ(r.log, (std::vector<std::string>{"exec:quote:BTC:10", "exec:quote:BTC:12"}));
    EXPECT_EQ(bus.stats().sent, 2u);
}

TEST(MessageBusTyped, RequestAndResponseMayDifferInType) {
    TypedBus bus;
    ASSERT_TRUE((bus.register_service<Quote, Trade>("Fill", [](const Quote& q, TypedBus::Responder<Trade> reply) {
        EXPECT_TRUE(reply(Trade{q.instrument, q.px * 2}));
    })));

    std::vector<std::string> answers;
    ASSERT_TRUE(bus.request<Trade>("Fill", Quote{"BTC", 21}, [&](const Trade& t) { answers.push_back(describe(t)); }));
    EXPECT_EQ(answers, std::vector<std::string>{"trade:BTC:42"});
    EXPECT_EQ(bus.stats().pending_requests, 0u);
}

TEST(MessageBusTyped, RequestOfAnotherTypeIsRejected) {
    TypedBus bus;
    bool served = false;
    ASSERT_TRUE((bus.register_service<Quote, Trade>("Fill", [&](const Quote&, TypedBus::Responder<Trade>) { served = true; })));

    EXPECT_FALSE(bus.request<Trade>("Fill", Trade{"BTC", 1}, [](const Trade&) {})); // wrong request type
    EXPECT_FALSE(bus.request<Quote>("Fill", Quote{"BTC", 1}, [](const Quote&) {})); // wrong response type
    EXPECT_TRUE(bus.request<Trade>("Fill", TypedBus::Message(Quote{"BTC", 1}), [](const Trade&) {}));
    EXPECT_TRUE(served);
    EXPECT_EQ(bus.stats().requests, 1u);
}

TEST(MessageBusTyped, MoveOnlyMessagesAreSupported) {
    scoof::MessageBus<std::unique_ptr<int>, std::string> bus;
    int value = 0;
    auto sub = bus.subscribe<std::unique_ptr<int>>("t", [&](const std::unique_ptr<int>& ptr) { value = *ptr; });

    EXPECT_EQ(bus.publish("t", std::make_unique<int>(5)), 1u);
    EXPECT_EQ(value, 5);
}
