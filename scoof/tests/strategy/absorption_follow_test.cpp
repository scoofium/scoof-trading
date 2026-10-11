// AbsorptionFollow, as the robot offers it, in a backtest of a book and trades of the test's
// own: that it joins the level that absorbs the flow, waits its turn there, and leaves when the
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
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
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

    using BookUpdates = scoof::sim::BookQuoteSource<Updates, scoof::QuoteTick, scoof::TradeTick, scoof::Bar, OrderBookDeltas>;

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
    // place in the queue unless told otherwise.
    scoof::sim::BacktestResult run(const Market& market, RecordingReporter& said, std::vector<std::pair<std::string_view, std::string_view>> own = {},
                                   const scoof::sim::TouchFill touch = scoof::sim::TouchFill::Queue) {
        own.emplace_back("qty", "2");
        own.emplace_back("ratio", "1.5");
        const auto plan = plan_of(own);
        EXPECT_TRUE(plan) << (plan ? "" : plan.error().detail);
        auto instruments = scoof::robot::backtest_instruments(plan->instruments[0], {});
        EXPECT_TRUE(instruments);
        const auto result = scoof::robot::run_plan(*plan, std::move(*instruments),
                                                   {.matching = {.touch = touch}, .deposits = {{.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(100000, 0)}}},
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
    for (const std::string_view option: {"instrument", "qty", "window", "ratio", "kept", "hold", "wait", "exit-wait"}) {
        EXPECT_NE(factory->param(option), nullptr) << option;
    }

    const auto plan = plan_of();
    ASSERT_TRUE(plan) << plan.error().detail;
    ASSERT_EQ(plan->instruments.size(), 1u);
    EXPECT_EQ(plan->instruments[0].value(), PERP);
    EXPECT_EQ(*plan->params.find("ratio"), "3");
    EXPECT_EQ(*plan->params.find("hold"), "60");
    EXPECT_EQ(*plan->params.find("wait"), "10");
    EXPECT_EQ(*plan->params.find("exit-wait"), "5");
    EXPECT_EQ(plan->strategy->param("passive"), nullptr); // it always joins: there is no other way in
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
    EXPECT_EQ(plan_of({{"wait", "0"}}).error().detail, "\"wait\": 0 is not seconds an entry order waits, at least 1");
    EXPECT_EQ(plan_of({{"exit-wait", "-1"}}).error().detail, "\"exit-wait\": -1 is not seconds the order that takes it out waits, or 0 for a market order");
    EXPECT_TRUE(plan_of({{"exit-wait", "0"}}));
    EXPECT_EQ(plan_of({{"passive", "true"}}).error().detail, "\"passive\" is no parameter of the strategy absorption");
    EXPECT_TRUE(plan_of({{"ratio", "1.5"}, {"kept", "0"}}));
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
    EXPECT_FALSE(said.said(ReportLevel::info, "joining the bid")); // no order was sent for either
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
    using scoof::sim::TouchFill;
}

TEST(AbsorptionFollowTest, JoinsABidThatAbsorbsIsFilledInItsTurnAndLeavesWhenItGivesWay) {
    Market market = selling_absorbed();
    // It bids at 100.00 at three seconds, behind the 48 the book shows there. A sale of 60
    // fills it; then the bid goes.
    market.trade(3500ms, AggressorSide::Seller, 10000, 60).book(4s, {level(BookSide::Bid, 10000, 0)});
    RecordingReporter said;
    const auto result = run(market, said, {{"exit-wait", "0"}}); // out with a market order

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(2000, 3));
    EXPECT_EQ(result.fills[0].last_price, Price<>(10000, 2)); // at the bid it joined: no spread paid
    EXPECT_EQ(result.fills[0].liquidity_side, LiquiditySide::Maker);
    EXPECT_EQ(result.fills[0].ts_event, 3500ms);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell); // out across the spread
    EXPECT_EQ(result.fills[1].last_price, Price<>(9999, 2));
    EXPECT_EQ(result.fills[1].liquidity_side, LiquiditySide::Taker);
    EXPECT_EQ(result.fills[1].ts_event, 4s);
    ASSERT_TRUE(result.risk);
    EXPECT_EQ(result.risk->denied, 0u);

    EXPECT_TRUE(said.said(ReportLevel::info, "bid 100.00 absorbed 80.000 into 50.000 shown (1.6x), 98% kept"));
    EXPECT_TRUE(said.said(ReportLevel::info, "joining the bid at 100.00 with 2.000"));
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: the bid it followed gave way"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(AbsorptionFollowTest, AFirstFillIsThePositionHeldItsTimeAndNotEnteredThereAgain) {
    Market market = selling_absorbed();
    // A sale of 49: 48 to those ahead, one to it. The bid holds and goes on absorbing after it
    // has left; the market is last heard of at twenty seconds.
    market.trade(3500ms, AggressorSide::Seller, 10000, 49).trade(9s, AggressorSide::Seller, 10000, 90).book(20s, {level(BookSide::Ask, 10002, 15)});
    RecordingReporter said;
    const auto result = run(market, said, {{"hold", "5"}, {"exit-wait", "0"}});

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(1000, 3)); // half of what it bid for
    EXPECT_EQ(result.fills[0].liquidity_side, LiquiditySide::Maker);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(1000, 3)); // it leaves what it has
    EXPECT_EQ(result.fills[1].ts_event, 8500ms);                   // held five seconds from the fill
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 2u); // the entry, and the way out: nothing left resting
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: held long enough"));

    // That bid is not joined a second time, for all it absorbs after.
    int joined = 0;
    for (const std::string& line: said.lines(ReportLevel::info)) {
        joined += line.find("joining the bid") != std::string::npos ? 1 : 0;
    }
    EXPECT_EQ(joined, 1);
}

TEST(AbsorptionFollowTest, AnOrderNotFilledInTimeIsWithdrawn) {
    Market market = selling_absorbed();
    market.book(20s, {level(BookSide::Ask, 10002, 15)}); // nothing trades; the clock moves on
    RecordingReporter said;
    const auto result = run(market, said, {{"wait", "4"}});

    EXPECT_TRUE(result.fills.empty());
    EXPECT_TRUE(said.said(ReportLevel::info, "joining the bid at 100.00"));
    EXPECT_TRUE(said.said(ReportLevel::info, "not entering: not filled in time"));
    EXPECT_TRUE(said.said(ReportLevel::info, "stopping: 0 orders canceled, flat")); // nothing was left resting
}

TEST(AbsorptionFollowTest, AnOrderStaysWhenItsLevelGivesWayUntilItsTimeIsUp) {
    Market market = selling_absorbed();
    // The bid it joined is pulled before anything trades into it, and nothing trades after: its
    // order stays the four seconds it was given, and no less.
    market.book(3200ms, {level(BookSide::Bid, 10000, 0)}).book(3300ms, {level(BookSide::Bid, 9999, 12)}).book(20s, {level(BookSide::Ask, 10002, 15)});
    RecordingReporter said;
    const auto result = run(market, said, {{"wait", "4"}});

    EXPECT_TRUE(result.fills.empty());
    EXPECT_FALSE(said.said(ReportLevel::info, "gave way"));
    EXPECT_TRUE(said.said(ReportLevel::info, "not entering: not filled in time"));
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 1u);
}

TEST(AbsorptionFollowTest, JoinsAnAskThatAbsorbsToGoShort) {
    Market market;
    market.trade(2s, AggressorSide::Buyer, 10001, 70).book(2100ms, {level(BookSide::Ask, 10001, 40)}).trade(3s, AggressorSide::Buyer, 10001, 50);
    RecordingReporter said;
    const auto result = run(market, said);

    // Offered at 100.01 behind the 40 there: the 50 bought fill it two of the ten left over.
    ASSERT_GE(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[0].last_price, Price<>(10001, 2));
    EXPECT_EQ(result.fills[0].liquidity_side, LiquiditySide::Maker);
    EXPECT_TRUE(said.said(ReportLevel::info, "joining the ask at 100.01 with 2.000"));
}

TEST(AbsorptionFollowTest, OnAVenueThatNeverFillsATouchItIsInOnlyWhenTradedThrough) {
    Market market = selling_absorbed();
    // Sold at its price, which such a venue does not fill; then through it, which does: and
    // the bid it joined is gone with that.
    market.trade(3500ms, AggressorSide::Seller, 10000, 60).trade(3800ms, AggressorSide::Seller, 9999, 5).book(4s, {level(BookSide::Bid, 10000, 0)});
    RecordingReporter said;
    const auto result = run(market, said, {{"exit-wait", "0"}}, TouchFill::Never);

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].ts_event, 3800ms); // not at the touch
    EXPECT_EQ(result.fills[0].last_price, Price<>(10000, 2));
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
}

TEST(AbsorptionFollowTest, LeavesByAnOrderAtTheOtherSideAsAMaker) {
    Market market = selling_absorbed();
    // In at 100.00 as before, and the bid goes. It offers its two at the ask of 100.01, behind
    // the 40 there; buyers take 45, and it is out, the spread earned, not paid.
    market.trade(3500ms, AggressorSide::Seller, 10000, 60).book(4s, {level(BookSide::Bid, 10000, 0)}).trade(5s, AggressorSide::Buyer, 10001, 45);
    RecordingReporter said;
    const auto result = run(market, said);

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_quantity, Quantity<>(2000, 3));
    EXPECT_EQ(result.fills[1].last_price, Price<>(10001, 2));
    EXPECT_EQ(result.fills[1].liquidity_side, LiquiditySide::Maker);
    EXPECT_EQ(result.fills[1].ts_event, 5s);
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 2u); // in and out: no market order was needed
    EXPECT_TRUE(said.said(ReportLevel::info, "leaving: the bid it followed gave way"));
    EXPECT_TRUE(said.said(ReportLevel::info, "offering 2.000 at 100.01 to go flat"));
    EXPECT_FALSE(said.said(ReportLevel::info, "not out in time"));
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(AbsorptionFollowTest, AnOfferNotTakenInTimeGivesWayToTheMarket) {
    Market market = selling_absorbed();
    // The same, but nobody buys at 100.01: after its three seconds there, it sells at the
    // bid, which is 99.99 by then. The market is last heard of at twenty seconds.
    market.trade(3500ms, AggressorSide::Seller, 10000, 60).book(4s, {level(BookSide::Bid, 10000, 0)}).book(20s, {level(BookSide::Ask, 10002, 15)});
    RecordingReporter said;
    const auto result = run(market, said, {{"exit-wait", "3"}});

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[1].side, OrderSide::Sell);
    EXPECT_EQ(result.fills[1].last_price, Price<>(9999, 2));
    EXPECT_EQ(result.fills[1].liquidity_side, LiquiditySide::Taker);
    EXPECT_EQ(result.fills[1].ts_event, 7s); // three seconds from the offer
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.orders, 3u); // the entry, the offer, the market order
    EXPECT_TRUE(said.said(ReportLevel::info, "not out in time: leaving at the market"));
    EXPECT_TRUE(said.said(ReportLevel::info, "stopping: 0 orders canceled, flat")); // the offer was taken back
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}
