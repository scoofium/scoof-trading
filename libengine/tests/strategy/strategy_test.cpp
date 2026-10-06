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
#include <vector>

#include "AggressorSide.h"
#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "bar/BarType.h"
#include "data/DataEngine.h"
#include "data/InternalBars.h"
#include "indicator/Averages.h"
#include "indicator/Inputs.h"
#include "strategy/Strategy.h"
#include "time/ManualClock.h"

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
        explicit Watcher(Context context):
            Strategy("watcher", context) {}

        std::vector<std::string> seen;
        std::function<void()> on_start_extra;

        using Strategy::cancel_timer;
        using Strategy::every;
        using Strategy::at;
        using Strategy::subscribe;
        using Strategy::unsubscribe;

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
        }

        void on_quote(const QuoteTick& quote) override {
            seen.push_back(std::format("quote {}", quote.bid().raw()));
        }

        void on_bar(const Bar& bar) override {
            seen.push_back(std::format("bar {} sma {}", bar.ts_event().count(), _sma->ready() ? _sma->value() : -1.0));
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
        }

        bool quote(const std::chrono::milliseconds at, const std::int64_t bid) {
            const auto id = *scoof::InstrumentId::from(INSTRUMENT);
            return engine.process(QuoteTick(id, 1, 3, bid, bid + 1, 1, 1, at, at));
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
        Strategy::Context context{.data = engine, .bus = bus, .clock = clock};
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
    const auto every = watcher.every(10s, [&] { ticks.push_back(clock.now()); });
    watcher.at(25s, [&] { once.push_back(clock.now()); });
    const auto cancelled = watcher.at(15s, [&] { once.push_back(clock.now()); });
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
