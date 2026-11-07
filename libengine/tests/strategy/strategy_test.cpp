#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "engine/data/DataEngine.h"
#include "engine/data/InternalBars.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/indicator/Inputs.h"
#include "engine/indicator/Sma.h"
#include "engine/risk/RiskEngine.h"
#include "engine/strategy/Strategy.h"
#include "engine/time/ManualClock.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "support/execution_support.h"

namespace {
    using scoof::Bar;
    using scoof::ComponentState;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using namespace std::chrono_literals;

    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    using Strategy = scoof::Strategy<QuoteTick, TradeTick, Bar>;

    constexpr std::string_view INSTRUMENT = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view MINUTE = "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-INTERNAL";
    constexpr std::string_view EXTERNAL_MINUTE = "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL";

    const scoof::BarType& external_minute() {
        static const scoof::BarType type = *scoof::BarType::from(EXTERNAL_MINUTE);
        return type;
    }

    Bar bar_at(const std::chrono::milliseconds at, const std::int64_t close) {
        const Price<> price(close, 1);
        return *Bar::from(external_minute(), price, price, price, price, Quantity<>(1, 3), at, at);
    }

    // A venue's client: what it is asked, as "+quotes <key>"; requests answered when the test says.
    class VenueClient final: public Engine::Client {
    public:
        explicit VenueClient(std::vector<std::string>& log):
            Engine::Client("BYBIT", "BYBIT"),
            _log(log) {}

        void start() override {}
        void stop() override {}
        void reset() override {}

        void subscribe(const Engine::DataType type, const std::string_view key) override {
            _log.push_back(std::format("+{} {}", type.name(), key));
        }

        void unsubscribe(const Engine::DataType type, const std::string_view key) override {
            _log.push_back(std::format("-{} {}", type.name(), key));
        }

        void request(const scoof::DataRequestId id, const Engine::DataRequest& request) override {
            _log.push_back(std::format("?{} {} limit {}", request.type.name(), request.key.view(), request.limit.value_or(0)));
            _pending.push_back(id);
        }

        // Answers the oldest request with `data`.
        bool answer(const std::vector<Engine::Data>& data) {
            const auto id = _pending.front();
            _pending.erase(_pending.begin());
            return handle_response(id, data);
        }

    private:
        std::vector<std::string>& _log;
        std::vector<scoof::DataRequestId> _pending;
    };

    // Watches quotes, and a 1-minute SMA of internal bars warmed up with the venue's bars.
    class Watcher final: public Strategy {
    public:
        explicit Watcher(Context context, const std::string_view id = "watcher"):
            Strategy(id, context) {}

        std::vector<std::string> seen;
        std::function<void()> on_start_extra;

        using Strategy::at;
        using Strategy::cancel;
        using Strategy::cancel_all;
        using Strategy::cancel_timer;
        using Strategy::every;
        using Strategy::limit;
        using Strategy::market;
        using Strategy::next_order_id;
        using Strategy::open_orders;
        using Strategy::order;
        using Strategy::subscribe;
        using Strategy::unsubscribe;
        using Strategy::waiting_for_orders;
        using Strategy::publish_value;

        bool cancel_on_stop = false;
        // Called from on_stop(), after it cancels.
        std::function<void()> on_stop_extra;
        // Called from on_orders_done(), after it is said.
        std::function<void()> when_orders_done;

    protected:
        void on_start() override {
            seen.push_back("start");
            subscribe<QuoteTick>(INSTRUMENT);
            subscribe<Bar>(MINUTE);
            _sma = bind<Bar>(MINUTE, scoof::indicator::Sma(2), scoof::indicator::input::close);
            request<Bar>(EXTERNAL_MINUTE, {.limit = 2}, [this](const std::span<const Bar> history) {
                seen.push_back(std::format("history {}", history.size()));
                for (const Bar& bar: history) {
                    _sma->update(scoof::indicator::input::close(bar));
                }
            });
            if (on_start_extra) {
                on_start_extra();
            }
        }

        void on_stop() override {
            seen.push_back("stop");
            if (cancel_on_stop) {
                cancel_all();
            }
            if (on_stop_extra) {
                on_stop_extra();
            }
        }

        void on_order_event(const scoof::Order& order, const scoof::OrderEvent& event) override {
            seen.push_back(std::format("order {}", scoof::test::name(event)));
            last_order = order.client_order_id();
        }

        void on_position(const scoof::Position& position) override {
            seen.push_back(std::format("position {}", position.quantity().raw()));
        }

        void on_orders_done() override {
            seen.push_back("orders done");
            if (when_orders_done) {
                when_orders_done();
            }
        }

    public:
        std::optional<scoof::ClientOrderId> last_order;

        void on_quote(const QuoteTick& quote) override {
            seen.push_back(std::format("quote {}", quote.bid().raw()));
        }

        void on_bar(const Bar& bar) override {
            seen.push_back(std::format("bar {} sma {}", bar.ts_venue().since_epoch().count(), _sma->ready() ? _sma->value() : -1.0));
        }

    private:
        scoof::indicator::Sma* _sma = nullptr;
    };

    class StrategyTest: public testing::Test {
    protected:
        void SetUp() override {
            auto made = std::make_unique<VenueClient>(venue_log);
            venue = made.get();
            ASSERT_TRUE(engine.register_client(std::move(made)));
            ASSERT_TRUE(engine.register_client(std::make_unique<scoof::InternalBars<QuoteTick, TradeTick, Bar>>(engine, bus, clock)));
            ASSERT_TRUE(engine.start());
            auto client = std::make_unique<scoof::test::ScriptedClient>("BYBIT", "BYBIT", orders_log);
            orders = client.get();
            ASSERT_TRUE(execution.register_client(std::move(client)));
            ASSERT_TRUE(execution.start());
        }

        bool quote(const std::chrono::milliseconds at, const std::int64_t bid) {
            const auto id = *scoof::InstrumentId::from(INSTRUMENT);
            return engine.process(QuoteTick::from(id, scoof::Price<>(bid, 1), scoof::Price<>(bid + 1, 1), scoof::Quantity<>(1, 3), scoof::Quantity<>(1, 3), at, at).value());
        }

        bool trade(const std::chrono::milliseconds at, const std::int64_t price) {
            clock.advance_to(at);
            const auto id = *scoof::InstrumentId::from(INSTRUMENT);
            return engine.process(*TradeTick::from(id, Price<>(price, 1), Quantity<>(1, 3), scoof::AggressorSide::Buyer, std::format("t{}", at.count()), at, at));
        }

        scoof::ManualClock clock;
        Engine::Bus bus;
        Engine engine{bus};
        std::vector<std::string> venue_log;
        VenueClient* venue = nullptr;
        scoof::Instruments instruments = scoof::test::instruments();
        scoof::ExecutionEngine execution{instruments, clock};
        std::vector<std::string> orders_log;
        scoof::test::ScriptedClient* orders = nullptr;
        Strategy::Context context{.data = engine, .bus = bus, .execution = execution, .instruments = instruments, .clock = clock};
    };
}

TEST_F(StrategyTest, StartingSubscribesAndTheDataReachesTheHooks) {
    Watcher watcher(context);
    EXPECT_EQ(watcher.state(), ComponentState::Ready);
    watcher.start();
    EXPECT_EQ(watcher.state(), ComponentState::Running);
    // Quotes from the venue; the internal bars from its trades; their history from the venue.
    EXPECT_EQ(venue_log, (std::vector<std::string>{"+quotes BTCUSDT-LINEAR.BYBIT", "+trades BTCUSDT-LINEAR.BYBIT",
                                                   "?bars BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL limit 2"}));

    ASSERT_TRUE(venue->answer({bar_at(60s, 1000), bar_at(120s, 1020)}));
    ASSERT_TRUE(quote(130s, 1015));
    ASSERT_TRUE(trade(150s, 1030));
    ASSERT_TRUE(trade(185s, 1040)); // closes the 180 s bar: the SMA has it when on_bar sees it
    EXPECT_EQ(watcher.seen, (std::vector<std::string>{"start", "history 2", "quote 1015", "bar 180000 sma 102.5"}));
}

TEST_F(StrategyTest, StoppingEndsItsSubscriptionsTimersAndRequests) {
    Watcher watcher(context);
    watcher.start();
    int fired = 0;
    watcher.every(10s, [&] { ++fired; });
    watcher.stop();
    EXPECT_EQ(watcher.state(), ComponentState::Stopped);
    EXPECT_EQ(watcher.seen, (std::vector<std::string>{"start", "stop"}));
    EXPECT_EQ(venue_log.back(), "-trades BTCUSDT-LINEAR.BYBIT"); // the last of its subscriptions
    EXPECT_EQ(engine.subscriptions().size(), 0u);

    ASSERT_TRUE(venue->answer({bar_at(60s, 1000)})); // a late answer: dropped
    ASSERT_TRUE(quote(130s, 1015));
    clock.advance_to(100s);
    EXPECT_EQ(watcher.seen.size(), 2u);
    EXPECT_EQ(fired, 0);
    EXPECT_FALSE(watcher.subscribe<QuoteTick>(INSTRUMENT)); // not running

    // A new start makes it all again.
    watcher.start();
    EXPECT_EQ(watcher.seen.back(), "start");
    ASSERT_TRUE(quote(140s, 1016));
    EXPECT_EQ(watcher.seen.back(), "quote 1016");
}

TEST_F(StrategyTest, SubscriptionsAreCounted) {
    Watcher watcher(context);
    watcher.start();
    ASSERT_TRUE(watcher.subscribe<QuoteTick>(INSTRUMENT)); // a second time
    ASSERT_TRUE(watcher.unsubscribe<QuoteTick>(INSTRUMENT));
    ASSERT_TRUE(quote(130s, 1015));
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("quote 1015")), 1); // one hook, however many subscribes
    EXPECT_EQ(engine.subscription_count(Engine::DataType::of<QuoteTick>(), INSTRUMENT), 1u);

    ASSERT_TRUE(watcher.unsubscribe<QuoteTick>(INSTRUMENT));
    EXPECT_FALSE(watcher.unsubscribe<QuoteTick>(INSTRUMENT));
    EXPECT_EQ(engine.subscription_count(Engine::DataType::of<QuoteTick>(), INSTRUMENT), 0u);
    ASSERT_TRUE(quote(140s, 1016));
    EXPECT_EQ(watcher.seen.back(), "quote 1015");
}

TEST_F(StrategyTest, StrategiesShareTheEnginesSubscriptions) {
    Watcher first(context);
    Watcher second(context);
    first.start();
    second.start();
    EXPECT_EQ(engine.subscription_count(Engine::DataType::of<QuoteTick>(), INSTRUMENT), 2u);
    EXPECT_EQ(std::ranges::count(venue_log, std::string("+quotes BTCUSDT-LINEAR.BYBIT")), 1);
    ASSERT_TRUE(quote(130s, 1015));
    EXPECT_EQ(first.seen.back(), "quote 1015");
    EXPECT_EQ(second.seen.back(), "quote 1015");

    first.stop();
    EXPECT_EQ(std::ranges::count(venue_log, std::string("-quotes BTCUSDT-LINEAR.BYBIT")), 0); // the second still has them
    ASSERT_TRUE(quote(140s, 1016));
    EXPECT_EQ(second.seen.back(), "quote 1016");
}

TEST_F(StrategyTest, TimersKeepTheClocksTime) {
    Watcher watcher(context);
    watcher.start();
    std::vector<std::chrono::milliseconds> ticks;
    std::vector<std::chrono::milliseconds> once;
    const auto every = watcher.every(10s, [&] { ticks.push_back(clock.now().since_epoch()); });
    watcher.at(25s, [&] { once.push_back(clock.now().since_epoch()); });
    const auto cancelled = watcher.at(15s, [&] { once.push_back(clock.now().since_epoch()); });
    EXPECT_TRUE(watcher.cancel_timer(cancelled));

    clock.advance_to(35s);
    EXPECT_EQ(ticks, (std::vector<std::chrono::milliseconds>{10s, 20s, 30s}));
    EXPECT_EQ(once, (std::vector<std::chrono::milliseconds>{25s}));
    EXPECT_FALSE(watcher.cancel_timer(cancelled)); // gone already

    EXPECT_TRUE(watcher.cancel_timer(every));
    clock.advance_to(60s);
    EXPECT_EQ(ticks.size(), 3u);
}

TEST_F(StrategyTest, ATimerMayCancelItselfOrStopTheStrategy) {
    Watcher watcher(context);
    watcher.start();
    int fired = 0;
    Watcher::TimerId self = 0;
    self = watcher.every(10s, [&] {
        ++fired;
        watcher.cancel_timer(self);
    });
    watcher.every(15s, [&] { watcher.stop(); });
    clock.advance_to(60s);
    EXPECT_EQ(fired, 1);
    EXPECT_EQ(watcher.state(), ComponentState::Stopped);
}

TEST_F(StrategyTest, AStrategyGoneEndsWhatItHeld) {
    {
        Watcher watcher(context);
        watcher.start();
        watcher.every(10s, [] {});
    }
    EXPECT_EQ(engine.subscriptions().size(), 0u);
    EXPECT_EQ(clock.pending(), 0u);
    ASSERT_TRUE(venue->answer({bar_at(60s, 1000)})); // to no one: no harm
    ASSERT_TRUE(quote(130s, 1015));
}

TEST_F(StrategyTest, OrdersGoThroughTheExecutionEngineAndWhatBecomesOfThemComesBack) {
    clock.advance_to(1700000000000ms);
    Watcher watcher(context);
    watcher.start();
    const auto id = watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3));
    ASSERT_TRUE(id);
    EXPECT_EQ(id->value(), "watcher17000000000001"); // its id's letters, when it started, a count
    EXPECT_EQ(orders_log, (std::vector<std::string>{"submit watcher17000000000001"}));
    EXPECT_EQ(watcher.open_orders().size(), 1u);

    ASSERT_TRUE(orders->report(scoof::test::accepted(id->value())));
    ASSERT_TRUE(orders->report(scoof::test::filled(id->value(), "t1", 5, 650000)));
    EXPECT_EQ(watcher.seen, (std::vector<std::string>{"start", "order submitted", "order accepted", "order filled", "position 5"}));
    EXPECT_EQ(watcher.order(*id)->status(), scoof::OrderStatus::Filled);
    EXPECT_TRUE(watcher.open_orders().empty());
}

TEST_F(StrategyTest, OrdersTheInstrumentCannotTakeAreRefused) {
    Watcher watcher(context);
    EXPECT_EQ(watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3)).error(), scoof::ExecutionEngineError::InvalidState);
    watcher.start();
    EXPECT_EQ(watcher.market(*scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT"), scoof::OrderSide::Buy, Quantity<>(5, 3)).error(),
              scoof::ExecutionEngineError::UnknownInstrument);
    // A price finer than the 0.1 tick; a size finer than 0.001.
    EXPECT_EQ(watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(6500005, 2)).error(),
              scoof::ExecutionEngineError::InvalidOrder);
    EXPECT_EQ(watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 4)).error(), scoof::ExecutionEngineError::InvalidOrder);
    // At a coarser precision, which fits: taken at the instrument's.
    const auto coarse = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(1, 2), Price<>(65000, 0));
    ASSERT_TRUE(coarse);
    EXPECT_EQ(watcher.order(*coarse)->price(), Price<>(650000, 1));
    EXPECT_EQ(watcher.order(*coarse)->quantity(), Quantity<>(10, 3));
}

TEST_F(StrategyTest, AStrategyTouchesOnlyItsOwnOrders) {
    Watcher first(context, "first");
    Watcher second(context, "second");
    first.start();
    second.start();
    const auto mine = first.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3));
    ASSERT_TRUE(mine);
    EXPECT_EQ(second.cancel(*mine).error(), scoof::ExecutionEngineError::UnknownOrder);
    EXPECT_EQ(second.order(*mine), nullptr);
    EXPECT_TRUE(second.open_orders().empty());
    EXPECT_EQ(std::ranges::count(second.seen, std::string("order submitted")), 0);
}

TEST_F(StrategyTest, OnStopItMayCancelItsOrdersThenHearsNoMore) {
    Watcher watcher(context);
    watcher.cancel_on_stop = true;
    watcher.start();
    const auto id = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(600000, 1));
    ASSERT_TRUE(id);
    ASSERT_TRUE(orders->report(scoof::test::accepted(id->value())));
    watcher.stop();
    EXPECT_EQ(orders_log.back(), std::format("cancel {}", id->value()));

    const auto heard = watcher.seen.size();
    ASSERT_TRUE(orders->report(scoof::test::canceled(id->value()))); // the engine has it, the strategy no longer listens
    EXPECT_EQ(watcher.seen.size(), heard);
    EXPECT_EQ(execution.order(*id)->status(), scoof::OrderStatus::Canceled);
}

TEST_F(StrategyTest, OrderIdsStayUniqueAcrossStarts) {
    Watcher watcher(context);
    watcher.start();
    const auto first = watcher.next_order_id();
    watcher.stop();
    clock.advance_to(1s);
    watcher.start();
    const auto second = watcher.next_order_id();
    EXPECT_NE(first, second);
    EXPECT_EQ(second.value(), "watcher00000000010001");
}

TEST_F(StrategyTest, OrdersTheRiskEngineDeniesNeverReachTheVenue) {
    scoof::RiskEngine risk(execution, instruments, clock, {.limits = {.max_order_quantity = Quantity<>(1, 2)}});
    Watcher watcher(context);
    watcher.start();
    EXPECT_EQ(watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(11, 3)).error(), scoof::ExecutionEngineError::RiskDenied);
    EXPECT_EQ(risk.last_denial(), scoof::RiskDenial::OrderQuantityLimit);
    ASSERT_TRUE(watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(10, 3)));
    EXPECT_EQ(orders_log.size(), 1u);
    EXPECT_EQ(watcher.open_orders().size(), 1u);
}

TEST_F(StrategyTest, OrdersDoneComesOnlyAfterItAskedWhetherToWait) {
    Watcher watcher(context);
    watcher.start();
    const auto id = watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3));
    ASSERT_TRUE(id);
    ASSERT_TRUE(orders->report(scoof::test::accepted(id->value())));
    ASSERT_TRUE(orders->report(scoof::test::filled(id->value(), "t1", 5, 650000)));
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("orders done")), 0); // it never asked
    EXPECT_FALSE(watcher.waiting_for_orders());                                 // and nothing is open
}

TEST_F(StrategyTest, AFillThatEndsTheWaitIsCalledBackWithItsPosition) {
    Watcher watcher(context);
    watcher.start();
    const auto id = watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3));
    ASSERT_TRUE(id);
    EXPECT_TRUE(watcher.waiting_for_orders());
    ASSERT_TRUE(orders->report(scoof::test::accepted(id->value())));
    EXPECT_EQ(watcher.seen.back(), "order accepted"); // still open: not done
    ASSERT_TRUE(orders->report(scoof::test::filled(id->value(), "t1", 5, 650000)));
    // After the position the fill moved, so that the strategy acts from that.
    EXPECT_EQ(watcher.seen, (std::vector<std::string>{"start", "order submitted", "order accepted", "order filled", "position 5", "orders done"}));
}

TEST_F(StrategyTest, OrdersDoneWaitsForEveryOrderAndComesOnce) {
    Watcher watcher(context);
    watcher.start();
    const auto first = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(600000, 1));
    const auto second = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(590000, 1));
    ASSERT_TRUE(first && second);
    EXPECT_TRUE(watcher.waiting_for_orders());
    EXPECT_TRUE(watcher.waiting_for_orders()); // asked twice, called back once
    ASSERT_TRUE(orders->report(scoof::test::canceled(first->value())));
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("orders done")), 0); // the second is open
    ASSERT_TRUE(orders->report(scoof::test::canceled(second->value())));
    EXPECT_EQ(watcher.seen.back(), "orders done"); // right after the cancel that ended the last
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("orders done")), 1);
}

TEST_F(StrategyTest, AnOrderDoneInsideOrdersDoneCallsNothingBackAgain) {
    Watcher watcher(context);
    watcher.start();
    // Its first order rests.
    const auto resting = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(600000, 1));
    ASSERT_TRUE(resting);
    EXPECT_TRUE(watcher.waiting_for_orders());
    // From now on the venue fills what it is sent as it is sent, as a simulated one may.
    orders->on_submit = [this](const scoof::Order& order) {
        ASSERT_TRUE(orders->report(scoof::test::accepted(order.client_order_id().value())));
        ASSERT_TRUE(orders->report(scoof::test::filled(order.client_order_id().value(), "t-" + std::string(order.client_order_id().value()), 5, 650000)));
    };
    // Once it is done, the strategy trades again, and that order fills before market() returns.
    watcher.when_orders_done = [&watcher] {
        watcher.when_orders_done = {};
        ASSERT_TRUE(watcher.market(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3)));
    };
    ASSERT_TRUE(orders->report(scoof::test::canceled(resting->value())));
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("orders done")), 1);
    EXPECT_TRUE(watcher.open_orders().empty());
}

TEST_F(StrategyTest, NothingIsCalledBackWhileItStops) {
    Watcher watcher(context);
    watcher.start();
    const auto id = watcher.limit(scoof::test::btc_perpetual(), scoof::OrderSide::Buy, Quantity<>(5, 3), Price<>(600000, 1));
    ASSERT_TRUE(id);
    EXPECT_TRUE(watcher.waiting_for_orders());
    // The venue cancels the order as on_stop() asks it to, before stop() returns: the strategy
    // still hears of it, but is not called back.
    watcher.cancel_on_stop = true;
    watcher.on_stop_extra = [this, &id] { ASSERT_TRUE(orders->report(scoof::test::canceled(id->value()))); };
    watcher.stop();
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("order canceled")), 1);
    EXPECT_EQ(std::ranges::count(watcher.seen, std::string("orders done")), 0);

    // Started again, it waits afresh.
    watcher.start();
    EXPECT_FALSE(watcher.waiting_for_orders());
}

TEST_F(StrategyTest, AValueShownGoesOnTheBusUnderTheStrategysTopic) {
    std::vector<std::string> topics;
    std::vector<std::string> shown;
    auto subscription = bus.subscribe<scoof::StrategyValue>("strategy.*", [&](const scoof::StrategyValue& value) {
        shown.push_back(std::format("{} {} {}", value.strategy, value.name, value.ts.since_epoch().count()));
        topics.push_back(std::visit([](const auto& v) { return std::format("{}", v); }, value.value));
    });
    auto fast_only = bus.subscribe<scoof::StrategyValue>("strategy.watcher.fast", [&](const scoof::StrategyValue&) { topics.push_back("fast only"); });

    Watcher watcher(context);
    watcher.publish_value("fast", 1.5); // not running: nothing
    EXPECT_TRUE(shown.empty());

    clock.advance_to(5000ms);
    watcher.start();
    watcher.publish_value("fast", 1.5);
    watcher.publish_value("long", true);
    watcher.publish_value("fills", 3);
    watcher.publish_value("state", std::string("waiting"));
    EXPECT_EQ(shown, (std::vector<std::string>{"watcher fast 5000", "watcher long 5000", "watcher fills 5000", "watcher state 5000"}));
    // Each of its kind: a number, a flag, a whole number, text; the name its topic's last part.
    EXPECT_EQ(topics, (std::vector<std::string>{"1.5", "fast only", "true", "3", "waiting"}));
}

TEST_F(StrategyTest, AValueKeepsItsKind) {
    std::vector<std::size_t> kinds;
    auto subscription = bus.subscribe<scoof::StrategyValue>("strategy.*", [&](const scoof::StrategyValue& value) { kinds.push_back(value.value.index()); });
    Watcher watcher(context);
    watcher.start();
    watcher.publish_value("a", true);
    watcher.publish_value("b", std::uint8_t{7}); // whole numbers of any width are one kind
    watcher.publish_value("c", 2.5f);
    watcher.publish_value("d", "text");
    EXPECT_EQ(kinds, (std::vector<std::size_t>{0, 1, 2, 3}));
}
