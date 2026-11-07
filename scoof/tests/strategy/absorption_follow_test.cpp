// AbsorptionFollow, as the robot offers it, in a backtest of a book and trades of the test's
// own: that it goes with the level that absorbs the flow, at the market, and leaves when the
// level gives way or its time is up.

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/bar/Bar.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/position/PositionSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/Robot.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/backtest/BacktestTypes.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/OptionErrc.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyOptions.h"
#include "scoof/strategy/BuiltinStrategies.h"
#include "sim/backtest/BacktestResult.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/matching/TouchFill.h"

namespace {
    using scoof::AggressorSide;
    using scoof::BookSide;
    using scoof::Money;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::robot::BacktestData;
    using scoof::robot::OptionErrc;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::strategies::builtin_strategies;
    using namespace std::chrono_literals;

    constexpr std::string_view PERP = "SOLUSDT-PERP.BINANCE";

    scoof::InstrumentId perp() {
        return *scoof::InstrumentId::from(PERP);
    }

    // Gives the updates it was made with, in order, as a reader of a file would.
    class Updates final {
    public:
        explicit Updates(std::vector<OrderBookDeltas> updates):
            _updates(std::move(updates)) {}

        [[nodiscard]]
        std::optional<OrderBookDeltas> next() {
            if (_next == _updates.size()) {
                return std::nullopt;
            }
            return _updates[_next++];
        }

    private:
        std::vector<OrderBookDeltas> _updates;
        std::size_t _next = 0;
    };

    using BookUpdates = scoof::robot::RobotTypes::apply_after<scoof::sim::BookQuoteSource, Updates>;

    // A level of PERP's book: `cents`, with `size` whole units; none of it removes the level.
    OrderBookDelta level(const BookSide side, const std::int64_t cents, const std::uint64_t size) {
        return OrderBookDelta::update(side, Price<>(cents, 2), Quantity<>(size * 1000, 3));
    }

    // What happens, in order, for a backtest to replay: the book's updates and the trades.
    class Market final {
    public:
        // The book starts with 50 bid at 100.00 and 40 offered at 100.01, at one second.
        Market() {
            book(1s, {level(BookSide::Bid, 10000, 50), level(BookSide::Bid, 9999, 10), level(BookSide::Ask, 10001, 40), level(BookSide::Ask, 10002, 10)}, true);
        }

        Market& book(const std::chrono::milliseconds at, std::vector<OrderBookDelta> deltas, const bool snapshot = false) {
            _updates.push_back(*OrderBookDeltas::from(perp(), 2, 3, std::move(deltas), snapshot, ++_sequence, at, at));
            return *this;
        }

        // `size` whole units traded at `cents`, by a seller or a buyer.
        Market& trade(const std::chrono::milliseconds at, const AggressorSide aggressor, const std::int64_t cents, const std::uint64_t size) {
            _trades.emplace_back(*scoof::TradeTick::from(perp(), Price<>(cents, 2), Quantity<>(size * 1000, 3), aggressor, std::to_string(_trades.size()), at, at));
            return *this;
        }

        // A position of `side` of `size` whole units liquidated, its bankruptcy price a dollar
        // past the market, as the venue pushes it.
        Market& liquidated(const std::chrono::milliseconds at, const scoof::PositionSide side, const std::uint64_t size) {
            const std::int64_t cents = side == scoof::PositionSide::Long ? 9900 : 10100;
            _trades.emplace_back(*scoof::Liquidation::from(perp(), side, Price<>(cents, 2), Quantity<>(size * 1000, 3), at, at));
            return *this;
        }

        // The book first, so that a trade meets it as it stood.
        [[nodiscard]]
        std::vector<std::unique_ptr<BacktestData>> data() const {
            std::vector<std::unique_ptr<BacktestData>> out;
            out.push_back(std::make_unique<BookUpdates>(Updates(_updates)));
            out.push_back(std::make_unique<scoof::robot::BacktestItems>(_trades));
            return out;
        }

    private:
        std::vector<OrderBookDeltas> _updates;
        std::vector<BacktestData::Data> _trades;
        std::uint64_t _sequence = 0;
    };

    // The absorption strategy with `own` options set, as name and value.
    auto plan_of(const std::vector<std::pair<std::string_view, std::string_view>>& own = {}) {
        StrategyOptions options{.strategy = "absorption"};
        for (const auto& [name, value]: own) {
            options.params.set(name, value);
        }
        return scoof::robot::plan_of(options, PERP, builtin_strategies());
    }

    // Runs the strategy, of 2 units and following a level that takes 1.5 times what it showed,
    // with `own` options besides, over `market`, on a venue that fills a resting order by its
    // place in the queue unless told otherwise, and that each order reaches `latency` after it
    // is sent, as a live venue's does.
    scoof::sim::BacktestResult run(const Market& market, RecordingReporter& said, std::vector<std::pair<std::string_view, std::string_view>> own = {},
                                   const scoof::sim::TouchFill touch = scoof::sim::TouchFill::Queue, const std::chrono::milliseconds latency = {}) {
        own.emplace_back("qty", "2");
        own.emplace_back("ratio", "1.5");
        const auto plan = plan_of(own);
        EXPECT_TRUE(plan) << (plan ? "" : plan.error().detail);
        auto instruments = scoof::robot::backtest_instruments(plan->instruments[0], {});
        EXPECT_TRUE(instruments);
        const auto result = scoof::robot::run_plan(*plan, std::move(*instruments),
                                                   {.latency = latency, .matching = {.touch = touch},
                                                    .deposits = {{.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(100000, 0)}}},
                                                   market.data(), said);
        EXPECT_TRUE(result) << (result ? "" : result.error().detail);
        return result.value_or(scoof::sim::BacktestResult{});
    }

    // Sellers hit the bid of 100.00 for 80 while it showed 50, and it is put back: at three
    // seconds it has taken 1.6 times what it showed.
    Market selling_absorbed() {
        Market market;
        market.trade(2s, AggressorSide::Seller, 10000, 30).book(2100ms, {level(BookSide::Bid, 10000, 48)}).trade(3s, AggressorSide::Seller, 10000, 50);
        return market;
    }
}

TEST(AbsorptionFollowTest, TheRobotOffersItAfterEmaCross) {
    const auto* factory = builtin_strategies().find("absorption");
    ASSERT_NE(factory, nullptr);
    EXPECT_NE(builtin_strategies().first(), factory);
    for (const std::string_view option: {"instrument", "qty", "window", "ratio", "kept", "hold", "liquidations"}) {
        EXPECT_NE(factory->param(option), nullptr) << option;
    }

    const auto plan = plan_of();
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), PERP);
    EXPECT_EQ(*plan->params.find("ratio"), "3");
    EXPECT_EQ(*plan->params.find("hold"), "60");
    EXPECT_EQ(*plan->params.find("liquidations"), "ignore");
    EXPECT_EQ(plan->strategy->param("wait"), nullptr); // market orders in and out: nothing waits
    EXPECT_FALSE(plan->venue_bars);
    // Held to its size: one position at a time, entered and left whole.
    EXPECT_EQ(plan->risk.limits.max_position_quantity, Quantity<>(1, 3));
    EXPECT_EQ(plan->risk.limits.max_order_quantity, Quantity<>(1, 3));
}

TEST(AbsorptionFollowTest, WhatItCannotTradeIsSaid) {
    EXPECT_EQ(plan_of({{"qty", "0"}}).error().detail, "0 is no quantity");
    EXPECT_EQ(plan_of({{"ratio", "0"}}).error().detail, "\"ratio\": 0 is not how many times what a level shows, above zero");
    EXPECT_EQ(plan_of({{"ratio", "much"}}).error().errc, OptionErrc::invalid_value);
    EXPECT_EQ(plan_of({{"window", "0"}}).error().detail, "\"window\": 0 is not seconds of flow counted, at least 1");
    EXPECT_EQ(plan_of({{"hold", "soon"}}).error().detail, "\"hold\": soon is not seconds a position is held, at least 1");
    EXPECT_EQ(plan_of({{"kept", "150"}}).error().detail, "\"kept\": 150 is not a percentage, 0 to 100");
    EXPECT_EQ(plan_of({{"fast", "5"}}).error().detail, "\"fast\" is no parameter of the strategy absorption");
    EXPECT_EQ(plan_of({{"wait", "5"}}).error().detail, "\"wait\" is no parameter of the strategy absorption");
    EXPECT_EQ(plan_of({{"liquidations", "maybe"}}).error().detail, "\"liquidations\": maybe is not ignore, require or avoid");
    EXPECT_TRUE(plan_of({{"ratio", "1.5"}, {"kept", "0"}}));
    EXPECT_TRUE(plan_of({{"liquidations", "require"}}));
    EXPECT_TRUE(plan_of({{"liquidations", "avoid"}}));
}

TEST(AbsorptionFollowTest, FlowTheLevelDoesNotKeepOrTakeEnoughOfIsNotFollowed) {
    // 80 sold into 50 shown, but the bid is left with nothing of it: it kept too little.
    Market drained;
    drained.trade(2s, AggressorSide::Seller, 10000, 30).book(2100ms, {level(BookSide::Bid, 10000, 20)}).trade(3s, AggressorSide::Seller, 10000, 50)
        .book(3100ms, {level(BookSide::Bid, 10000, 1)}).trade(3200ms, AggressorSide::Seller, 10000, 1);
    RecordingReporter said;
    // What it kept by three seconds is 50 of 80, so only a higher bar leaves it out.
    EXPECT_TRUE(run(drained, said, {{"kept", "90"}}).fills.empty());

    // Too little against what the level shows.
    Market light;
    light.trade(2s, AggressorSide::Seller, 10000, 30);
    EXPECT_TRUE(run(light, said).fills.empty());
    EXPECT_FALSE(said.said(ReportLevel::info, "absorbed"));
    EXPECT_FALSE(said.said(ReportLevel::info, "to go long")); // no order was sent for either
}

TEST(AbsorptionFollowTest, WithTradesAloneItNeverTrades) {
    std::vector<BacktestData::Data> trades;
    for (int i = 0; i < 5; ++i) {
        const auto at = std::chrono::seconds(i + 1);
        trades.emplace_back(*scoof::TradeTick::from(perp(), Price<>(10000, 2), Quantity<>(90000, 3), AggressorSide::Seller, std::to_string(i), at, at));
    }
    std::vector<std::unique_ptr<BacktestData>> data;
    data.push_back(std::make_unique<scoof::robot::BacktestItems>(std::move(trades)));
    const auto plan = plan_of({{"ratio", "1.5"}});
    ASSERT_TRUE(plan);
    auto instruments = scoof::robot::backtest_instruments(plan->instruments[0], {});
    ASSERT_TRUE(instruments);
    RecordingReporter said;
    const auto result = scoof::robot::run_plan(*plan, std::move(*instruments), {}, std::move(data), said);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result->fills.empty()); // no quote told it a level
}

namespace {
    using scoof::LiquiditySide;
}

TEST(AbsorptionFollowTest, GoesLongWithABidThatAbsorbsAndLeavesWhenItGivesWay) {
    Market market = selling_absorbed();
    // At three seconds the bid of 100.00 has absorbed: it buys at the ask. Then the bid goes.
    market.book(4s, {level(BookSide::Bid, 10000, 0)});
    RecordingReporter said;
    const auto result = run(market, said);

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(2000, 3));
    EXPECT_EQ(result.fills[0].last_price, Price<>(10001, 2)); // across the spread
    EXPECT_EQ(result.fills[0].liquidity_side, LiquiditySide::Taker);
    EXPECT_EQ(result.fills[0].ts_venue, 3s);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_price, Price<>(9999, 2)); // and back across it, at the bid left
    EXPECT_EQ(result.fills[1].liquidity_side, LiquiditySide::Taker);
    EXPECT_EQ(result.fills[1].ts_venue, 4s);
    ASSERT_TRUE(result.risk);
    EXPECT_EQ(result.risk->denied, 0u);

    EXPECT_TRUE(said.said(ReportLevel::info, "bid 100.00 absorbed 80.000 into 50.000 shown (1.6x), 98% kept"));
    EXPECT_TRUE(said.said(ReportLevel::info, "buy 2.000 to go long"));
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: the bid it followed gave way"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(AbsorptionFollowTest, APositionIsHeldItsTimeAndNotEnteredThereAgain) {
    Market market = selling_absorbed();
    // The bid holds and goes on absorbing after it has left; the market is last heard of at
    // twenty seconds.
    market.trade(9s, AggressorSide::Seller, 10000, 90).book(20s, {level(BookSide::Ask, 10002, 15)});
    RecordingReporter said;
    const auto result = run(market, said, {{"hold", "5"}});

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_price, Price<>(10000, 2)); // at the bid, which held
    EXPECT_EQ(result.fills[1].ts_venue, 8s);                  // five seconds from getting in
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 2u);
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: held long enough"));

    // That bid is not followed a second time, for all it absorbs after.
    int followed = 0;
    for (const std::string& line: said.lines(ReportLevel::info)) {
        followed += line.find("to go long") != std::string::npos ? 1 : 0;
    }
    EXPECT_EQ(followed, 1);
}

TEST(AbsorptionFollowTest, GoesShortWithAnAskThatAbsorbs) {
    Market market;
    market.trade(2s, AggressorSide::Buyer, 10001, 70).book(2100ms, {level(BookSide::Ask, 10001, 40)}).trade(3s, AggressorSide::Buyer, 10001, 50);
    RecordingReporter said;
    const auto result = run(market, said);

    ASSERT_GE(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[0].last_price, Price<>(10000, 2)); // at the bid
    EXPECT_EQ(result.fills[0].liquidity_side, LiquiditySide::Taker);
    EXPECT_TRUE(said.said(ReportLevel::info, "sell 2.000 to go short"));
}

TEST(AbsorptionFollowTest, WhileItsOrderIsUnderWayItWaitsAndActsOnceItIsDone) {
    // Orders take half a second to reach the venue. The bid it follows gives way at 3.2
    // seconds, while the order that gets it in, sent at three, is still under way; the market
    // is next heard of at ten seconds.
    Market market = selling_absorbed();
    market.book(3200ms, {level(BookSide::Bid, 10000, 0)}).book(10s, {level(BookSide::Ask, 10002, 15)});
    RecordingReporter said;
    const auto result = run(market, said, {}, scoof::sim::TouchFill::Queue, 500ms);

    // It waits the order out, and leaves as soon as it is done, not with the next tick.
    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_EQ(result.fills[0].ts_venue, 3500ms);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].ts_venue, 4s); // sent at 3.5 seconds, as the buy was filled
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 2u); // the move made once, not again with each tick
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: the bid it followed gave way"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(AbsorptionFollowTest, AskedToRequireLiquidationsItFollowsABidOnlyWhereLongsWereLiquidated) {
    // The selling the bid absorbed began with a long liquidated, within the window.
    Market forced = selling_absorbed();
    forced.liquidated(1500ms, scoof::PositionSide::Long, 20);
    RecordingReporter said;
    const auto result = run(forced, said, {{"liquidations", "require"}});
    ASSERT_GE(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_TRUE(said.said(ReportLevel::info, "only where the flow absorbed began with liquidations"));
    EXPECT_TRUE(said.said(ReportLevel::info, "bid 100.00 absorbed 80.000 into 50.000 shown (1.6x), 98% kept; 1 longs liquidated"));
}

TEST(AbsorptionFollowTest, AskedToRequireLiquidationsItLeavesOutABidWithoutThem) {
    RecordingReporter said;
    EXPECT_TRUE(run(selling_absorbed(), said, {{"liquidations", "require"}}).fills.empty());
    EXPECT_TRUE(said.said(ReportLevel::info, "bid 100.00 absorbed 80.000 into 50.000 shown (1.6x), not followed: no longs liquidated within 10s"));

    // Shorts liquidated are buying, not the selling the bid took; and longs liquidated before
    // the window are no longer in it.
    Market other = selling_absorbed();
    other.liquidated(1500ms, scoof::PositionSide::Short, 20);
    EXPECT_TRUE(run(other, said, {{"liquidations", "require"}}).fills.empty());
    Market old;
    old.liquidated(500ms, scoof::PositionSide::Long, 20);
    old.trade(12s, AggressorSide::Seller, 10000, 30).book(12100ms, {level(BookSide::Bid, 10000, 48)}).trade(13s, AggressorSide::Seller, 10000, 50);
    EXPECT_TRUE(run(old, said, {{"liquidations", "require"}}).fills.empty());

    // Each level is said once, however long it goes on absorbing.
    int told = 0;
    for (const std::string& line: said.lines(ReportLevel::info)) {
        told += line.find("not followed") != std::string::npos ? 1 : 0;
    }
    EXPECT_EQ(told, 3);
}

TEST(AbsorptionFollowTest, AskedToAvoidLiquidationsItFollowsOnlyWhereNoneCame) {
    Market forced = selling_absorbed();
    forced.liquidated(1500ms, scoof::PositionSide::Long, 20);
    RecordingReporter said;
    EXPECT_TRUE(run(forced, said, {{"liquidations", "avoid"}}).fills.empty());
    EXPECT_TRUE(said.said(ReportLevel::info, "not followed: 1 longs liquidated within 10s"));

    RecordingReporter quiet;
    const auto result = run(selling_absorbed(), quiet, {{"liquidations", "avoid"}});
    ASSERT_GE(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
}

TEST(AbsorptionFollowTest, ByDefaultLiquidationsChangeNothing) {
    Market forced = selling_absorbed();
    forced.liquidated(1500ms, scoof::PositionSide::Long, 20);
    RecordingReporter said;
    const auto result = run(forced, said);
    ASSERT_GE(result.fills.size(), 1u);
    EXPECT_TRUE(said.said(ReportLevel::info, "bid 100.00 absorbed 80.000 into 50.000 shown (1.6x), 98% kept"));
    EXPECT_FALSE(said.said(ReportLevel::info, "liquidated"));
}
