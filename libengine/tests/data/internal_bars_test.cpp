#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "engine/data/DataEngine.h"
#include "engine/data/InternalBars.h"
#include "engine/indicator/IndicatorBinding.h"
#include "engine/indicator/Inputs.h"
#include "engine/indicator/Sma.h"
#include "engine/time/ManualClock.h"
#include "model/bar/Bar.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::Bar;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using namespace std::chrono_literals;

    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    using Aggregation = scoof::InternalBars<QuoteTick, TradeTick, Bar>;

    constexpr std::string_view INSTRUMENT = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view MINUTE = "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-INTERNAL";

    // A venue's client: what the engine asks of it, as "+trades <key>" and "-trades <key>".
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

        void request(const scoof::DataRequestId id, const Engine::DataRequest&) override {
            static_cast<void>(handle_response(id, {}));
        }

    private:
        std::vector<std::string>& _log;
    };

    class InternalBarsTest: public testing::Test {
    protected:
        void make(const Aggregation::Options options = {}) {
            ASSERT_TRUE(engine.register_client(std::make_unique<VenueClient>(venue)));
            auto made = std::make_unique<Aggregation>(engine, bus, clock, options);
            aggregation = made.get();
            ASSERT_TRUE(engine.register_client(std::move(made)));
            ASSERT_TRUE(engine.start());
        }

        void SetUp() override {
            make();
        }

        bool subscribe(const std::string_view bar_type) {
            return engine.execute(Engine::Subscribe{.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(bar_type), .venue = scoof::CString<>("BYBIT")}).has_value();
        }

        bool unsubscribe(const std::string_view bar_type) {
            return engine.execute(Engine::Unsubscribe{.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(bar_type), .venue = scoof::CString<>("BYBIT")}).has_value();
        }

        // A trade at `price` tenths, of 0.001, at `at`.
        bool trade(const std::chrono::milliseconds at, const std::int64_t price) {
            const auto id = *scoof::InstrumentId::from(INSTRUMENT);
            return engine.process(*TradeTick::from(id, Price<>(price, 1), Quantity<>(1, 3), scoof::AggressorSide::Buyer, std::format("t{}", at.count()), at, at));
        }

        // As a backtest does: the clock moves to each trade's time before the trade.
        bool trade_at(const std::chrono::milliseconds at, const std::int64_t price) {
            clock.advance_to(at);
            return trade(at, price);
        }

        // Bars published on `bar_type`'s topic.
        Engine::Bus::Subscription collect(const std::string_view bar_type, std::vector<Bar>& bars) {
            return bus.subscribe<Bar>(Engine::topic<Bar>(bar_type), [&bars](const Bar& bar) { bars.push_back(bar); });
        }

        Engine::Bus bus;
        Engine engine{bus};
        scoof::ManualClock clock;
        std::vector<std::string> venue;
        Aggregation* aggregation = nullptr;
    };
}

TEST_F(InternalBarsTest, ServesInternalBarsFromTheVenuesTicks) {
    ASSERT_TRUE(subscribe(MINUTE));
    EXPECT_EQ(venue, (std::vector<std::string>{"+trades BTCUSDT-LINEAR.BYBIT"}));
    EXPECT_EQ(aggregation->aggregations(), 1u);

    // A venue's own bars still go to the venue.
    ASSERT_TRUE(subscribe("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"));
    EXPECT_EQ(venue.back(), "+bars BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(aggregation->aggregations(), 1u);
}

TEST_F(InternalBarsTest, AClientNamedOutrightWinsOverAClaim) {
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(MINUTE), .client_id = scoof::CString<>("BYBIT")}));
    EXPECT_EQ(venue, (std::vector<std::string>{std::format("+bars {}", MINUTE)}));
    EXPECT_EQ(aggregation->aggregations(), 0u);
}

TEST_F(InternalBarsTest, PublishesAndCachesTheBarsItBuilds) {
    std::vector<Bar> bars;
    auto subscription = collect(MINUTE, bars);
    ASSERT_TRUE(subscribe(MINUTE));
    ASSERT_TRUE(trade(10s, 1000));
    ASSERT_TRUE(trade(30s, 1010));
    ASSERT_TRUE(trade(50s, 990));
    EXPECT_TRUE(bars.empty());
    ASSERT_TRUE(trade(70s, 1005)); // past the minute: its bar closes

    ASSERT_EQ(bars.size(), 1u);
    const Bar& bar = bars.front();
    EXPECT_EQ(bar.bar_type().to_string(), MINUTE);
    EXPECT_EQ(bar.open(), Price<>(1000, 1));
    EXPECT_EQ(bar.high(), Price<>(1010, 1));
    EXPECT_EQ(bar.low(), Price<>(990, 1));
    EXPECT_EQ(bar.close(), Price<>(990, 1));
    EXPECT_EQ(bar.volume(), Quantity<>(3, 3));
    EXPECT_EQ(bar.ts_venue(), 60s);
    ASSERT_NE(engine.last<Bar>(MINUTE), nullptr);
    EXPECT_EQ(engine.last<Bar>(MINUTE)->close(), Price<>(990, 1));
}

TEST_F(InternalBarsTest, TimeBarsCloseOnTheClockInAQuietMarket) {
    std::vector<Bar> bars;
    auto subscription = collect(MINUTE, bars);
    ASSERT_TRUE(subscribe(MINUTE));
    ASSERT_TRUE(trade_at(10s, 1000));

    clock.advance_to(59s);
    EXPECT_TRUE(bars.empty());
    clock.advance_to(60s);
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].ts_venue(), 60s);
    EXPECT_EQ(bars[0].ts_local(), 60s);

    // And then every minute, flat at the last close, while nothing trades.
    clock.advance_to(185s);
    ASSERT_EQ(bars.size(), 3u);
    EXPECT_EQ(bars[2].ts_venue(), 180s);
    EXPECT_EQ(bars[2].open(), Price<>(1000, 1));
}

TEST(InternalBarsGrace, ATimeBarWaitsItsGraceForLateUpdates) {
    Engine::Bus bus;
    Engine engine(bus);
    scoof::ManualClock clock;
    std::vector<std::string> venue;
    ASSERT_TRUE(engine.register_client(std::make_unique<VenueClient>(venue)));
    ASSERT_TRUE(engine.register_client(std::make_unique<Aggregation>(engine, bus, clock, Aggregation::Options{.grace = 500ms})));
    ASSERT_TRUE(engine.start());
    std::vector<Bar> bars;
    auto subscription = bus.subscribe<Bar>(Engine::topic<Bar>(MINUTE), [&bars](const Bar& bar) { bars.push_back(bar); });
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(MINUTE)}));

    const auto id = *scoof::InstrumentId::from(INSTRUMENT);
    const auto trade = [&](const std::chrono::milliseconds at, const std::int64_t price) {
        return engine.process(*TradeTick::from(id, Price<>(price, 1), Quantity<>(1, 3), scoof::AggressorSide::Buyer, std::format("t{}", at.count()), at, at));
    };
    clock.advance_to(10s);
    ASSERT_TRUE(trade(10s, 1000));
    clock.advance_to(60s + 400ms);
    ASSERT_TRUE(trade(59s + 900ms, 1020)); // late, within the grace: still in the bar
    EXPECT_TRUE(bars.empty());
    clock.advance_to(60s + 500ms);
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].ts_venue(), 60s);
    EXPECT_EQ(bars[0].close(), Price<>(1020, 1));
}

TEST_F(InternalBarsTest, ABarIsOutAndItsIndicatorsUpdatedBeforeTheTickThatClosedItIsSeen) {
    ASSERT_TRUE(subscribe(MINUTE));
    std::vector<std::string> seen;
    // A strategy's handlers, at the default priority, subscribed before the indicator.
    auto trades = bus.subscribe<TradeTick>(Engine::topic<TradeTick>(INSTRUMENT), [&](const TradeTick& trade) {
        seen.push_back(std::format("trade {}", trade.ts_venue().since_epoch().count()));
    });
    std::function<void(const Bar&)> on_bar;
    auto bar_handler = bus.subscribe<Bar>(Engine::topic<Bar>(MINUTE), [&](const Bar& bar) { on_bar(bar); });
    auto sma = scoof::indicator::bind_indicator<Bar>(bus, Engine::topic<Bar>(MINUTE), scoof::indicator::Sma(1), scoof::indicator::input::close);
    on_bar = [&](const Bar& bar) {
        seen.push_back(std::format("bar {} sma {}", bar.ts_venue().since_epoch().count(), sma.ready() ? sma.value() : 0.0));
    };

    ASSERT_TRUE(trade(10s, 1000)); // the clock stays put: the trade closes the bar, not a timer
    ASSERT_TRUE(trade(70s, 1010));
    EXPECT_EQ(seen, (std::vector<std::string>{"trade 10000", "bar 60000 sma 100", "trade 70000"}));
}

TEST_F(InternalBarsTest, BarTypesShareTheirTicksUntilTheLastGoes) {
    ASSERT_TRUE(subscribe(MINUTE));
    ASSERT_TRUE(subscribe("BTCUSDT-LINEAR.BYBIT-5-TICK-LAST-INTERNAL"));
    ASSERT_TRUE(subscribe(MINUTE)); // counted by the engine
    EXPECT_EQ(venue, (std::vector<std::string>{"+trades BTCUSDT-LINEAR.BYBIT"}));
    EXPECT_EQ(aggregation->aggregations(), 2u);

    ASSERT_TRUE(unsubscribe(MINUTE));
    EXPECT_EQ(aggregation->aggregations(), 2u);
    ASSERT_TRUE(unsubscribe(MINUTE));
    ASSERT_TRUE(unsubscribe("BTCUSDT-LINEAR.BYBIT-5-TICK-LAST-INTERNAL"));
    EXPECT_EQ(aggregation->aggregations(), 0u);
    EXPECT_EQ(venue.back(), "-trades BTCUSDT-LINEAR.BYBIT");

    // Nothing built from here on, nor timers left.
    ASSERT_TRUE(trade_at(10s, 1000));
    clock.advance_to(120s);
    EXPECT_EQ(engine.last<Bar>(MINUTE), nullptr);
    EXPECT_EQ(clock.pending(), 0u);
}

TEST_F(InternalBarsTest, BarsOfQuotesFollowTheirPriceType) {
    constexpr std::string_view MID = "BTCUSDT-LINEAR.BYBIT-2-TICK-MID-INTERNAL";
    std::vector<Bar> bars;
    auto subscription = collect(MID, bars);
    ASSERT_TRUE(subscribe(MID));
    EXPECT_EQ(venue, (std::vector<std::string>{"+quotes BTCUSDT-LINEAR.BYBIT"}));

    const auto id = *scoof::InstrumentId::from(INSTRUMENT);
    ASSERT_TRUE(engine.process(QuoteTick::from(id, scoof::Price<>(1000, 1), scoof::Price<>(1002, 1), scoof::Quantity<>(5, 3), scoof::Quantity<>(7, 3), 1s, 1s).value()));
    ASSERT_TRUE(engine.process(QuoteTick::from(id, scoof::Price<>(1001, 1), scoof::Price<>(1005, 1), scoof::Quantity<>(5, 3), scoof::Quantity<>(7, 3), 2s, 2s).value()));
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].open(), Price<>(10010, 2)); // the mid, a digit finer: 100.10
    EXPECT_EQ(bars[0].close(), Price<>(10030, 2));
}

TEST_F(InternalBarsTest, StoppedItKeepsNoTimeUntilStartedAgain) {
    std::vector<Bar> bars;
    auto subscription = collect(MINUTE, bars);
    ASSERT_TRUE(subscribe(MINUTE));
    ASSERT_TRUE(trade_at(10s, 1000));
    ASSERT_TRUE(engine.stop());
    clock.advance_to(90s);
    EXPECT_TRUE(bars.empty());
    EXPECT_EQ(clock.pending(), 0u);

    ASSERT_TRUE(engine.start()); // the span past due: its bar closes at the clock's next move
    clock.advance_to(91s);
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].ts_venue(), 60s);
}

TEST_F(InternalBarsTest, ResetForgetsTheAggregations) {
    ASSERT_TRUE(subscribe(MINUTE));
    ASSERT_TRUE(trade_at(10s, 1000));
    ASSERT_TRUE(engine.stop());
    ASSERT_TRUE(engine.reset());
    EXPECT_EQ(aggregation->aggregations(), 0u);
    EXPECT_EQ(clock.pending(), 0u);
}

TEST_F(InternalBarsTest, HistoryOfInternalBarsIsAnsweredWithNothingYet) {
    std::optional<std::size_t> answered;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(MINUTE), .venue = scoof::CString<>("BYBIT")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { answered = data.size(); }));
    EXPECT_EQ(answered, 0u);
    EXPECT_EQ(venue, std::vector<std::string>{}); // not asked of the venue
}
