// Tests for the backtest's run and its report, on data and strategies of the test's own: what
// came of a plan, and what is said of it, with nothing printed.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/node/VenueErrc.h"
#include "model/bar/Bar.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/Robot.h"
#include "robot/backtest/BacktestRunner.h"
#include "robot/backtest/BacktestTypes.h"
#include "robot/report/RecordingReporter.h"
#include "robot/report/ReportLevel.h"
#include "robot/setup/Setup.h"
#include "robot/setup/StrategyOptions.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyFactory.h"
#include "robot/strategy/StrategyNeeds.h"
#include "robot/strategy/StrategyRegistry.h"
#include "sim/data/BookQuoteSource.h"
#include "sim/exchange/Deposit.h"
#include "support/test_strategies.h"

namespace {
    using scoof::Money;
    using scoof::Quantity;
    using scoof::robot::BacktestData;
    using scoof::robot::RecordingReporter;
    using scoof::robot::ReportLevel;
    using scoof::robot::StrategyOptions;
    using scoof::robot::StrategyRegistry;
    using scoof::robot::TradingPlan;
    using scoof::robot::test::PERP;
    using scoof::robot::test::perp_alone;

    // Five trades of PERP to replay.
    std::vector<std::unique_ptr<BacktestData>> five_trades() {
        std::vector<std::unique_ptr<BacktestData>> data;
        data.push_back(std::make_unique<scoof::robot::BacktestItems>(
            scoof::robot::test::trades_of(*scoof::InstrumentId::from(PERP), 5)));
        return data;
    }

    // 1000 USDT to trade with.
    scoof::sim::Deposit thousand() {
        return {.currency = *scoof::Currency::from(8, "USDT"), .amount = Money<>(1000, 0)};
    }

    const StrategyRegistry& registry() {
        static const StrategyRegistry made = scoof::robot::test::two_strategies();
        return made;
    }

    // The plan of the default strategy with `options` of its own set, as name and value.
    TradingPlan plan_with(const std::vector<std::pair<std::string_view, std::string_view>>& own = {}, const std::string_view strategy = "buyandhold") {
        StrategyOptions options{.strategy = std::string(strategy)};
        for (const auto& [name, value]: own) {
            options.params.set(name, value);
        }
        const auto plan = scoof::robot::plan_of(options, PERP, registry());
        EXPECT_TRUE(plan) << (plan ? "" : plan.error().detail);
        return plan.value_or(TradingPlan{});
    }
}

TEST(BacktestRunnerTest, RunsAPlanOverDataOnASimulatedVenue) {
    const TradingPlan plan = plan_with();
    RecordingReporter said;
    const auto result = scoof::robot::run_plan(plan, perp_alone(), {.fees = {.taker_ppm = 1000}, .deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(result) << result.error().detail;

    EXPECT_EQ(result->items, 5u);
    ASSERT_EQ(result->fills.size(), 1u);
    EXPECT_EQ(result->fills[0].last_quantity, Quantity<>(500, 3));
    ASSERT_TRUE(result->risk); // the plan's limits were the node's
    EXPECT_EQ(result->risk->denied, 0u);
    ASSERT_EQ(result->venues.size(), 1u);
    EXPECT_EQ(result->venues[0].venue, "BINANCE"); // the instrument's
    EXPECT_LT(result->venues[0].balances.at("USDT"), Money<>(100000000000, 8)); // the fee was charged

    // Nothing was printed: what the strategy said is all here, a detail a trade.
    EXPECT_EQ(said.lines(ReportLevel::detail).size(), 5u);
    EXPECT_EQ(said.lines(ReportLevel::info), std::vector<std::string>{"hold: buying 0.500"});
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
}

TEST(BacktestRunnerTest, ThePlansLimitsHoldTheStrategy) {
    // It asks for limits of its size, and then buys just that: within them.
    TradingPlan plan = plan_with({{"lots", "100"}});
    RecordingReporter said;
    const auto within = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(within);
    EXPECT_EQ(within->fills.size(), 1u);

    // Held tighter than it trades, its order is denied.
    plan.risk.limits.max_order_quantity = Quantity<>(50, 3);
    const auto beyond = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(beyond);
    EXPECT_TRUE(beyond->fills.empty());
    ASSERT_TRUE(beyond->risk);
    EXPECT_EQ(beyond->risk->denied, 1u);
    EXPECT_TRUE(said.said(ReportLevel::error, "the order was not submitted"));

    // The summary says what it was denied for.
    RecordingReporter summary;
    scoof::robot::report(*beyond, plan, summary);
    EXPECT_TRUE(summary.said(ReportLevel::info, "risk: 1 checked, 1 denied: 1 order quantity limit"));
}

TEST(BacktestRunnerTest, APlanABacktestCannotRunIsRefused) {
    RecordingReporter said;
    // An instrument that is not among the backtest's.
    const auto unknown = scoof::robot::run_plan(plan_with(), scoof::Instruments{}, {}, five_trades(), said);
    ASSERT_FALSE(unknown);
    EXPECT_EQ(unknown.error().errc, scoof::VenueErrc::unknown_instrument);

    // The venue's bars, which a backtest of ticks has not.
    const auto bars = scoof::robot::run_plan(plan_with({{"venue-bars", "true"}}), perp_alone(), {}, five_trades(), said);
    ASSERT_FALSE(bars);
    EXPECT_EQ(bars.error().errc, scoof::VenueErrc::unsupported);

    // No instrument at all: there is no venue to simulate.
    const auto none = scoof::robot::run_plan(plan_with({}, "idle"), perp_alone(), {}, five_trades(), said);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().errc, scoof::VenueErrc::unknown_instrument);
}

TEST(BacktestRunnerTest, FundingIsChargedToTheHeldPositionAndReported) {
    const TradingPlan plan = plan_with();
    auto data = five_trades();
    // Charged at 3s, on the 0.500 bought at the first trade: 0.01% of 0.500 at 100.00 paid.
    const auto at = std::chrono::seconds(3);
    data.push_back(std::make_unique<scoof::robot::BacktestItems>(std::vector<scoof::robot::RobotData>{
        scoof::FundingRate(*scoof::InstrumentId::from(PERP), scoof::Rate<>(1, 4), at, scoof::Price<>(10000, 2), at, at)}));
    RecordingReporter quiet;
    const auto result = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, std::move(data), quiet);
    ASSERT_TRUE(result) << result.error().detail;

    EXPECT_EQ(result->items, 6u);
    ASSERT_EQ(result->venues.size(), 1u);
    EXPECT_EQ(result->venues[0].funding.at("USDT"), Money<>(-500000, 8));
    EXPECT_EQ(result->venues[0].stats.funding_payments, 1u);
    EXPECT_EQ(result->venues[0].balances.at("USDT"), Money<>(99999500000, 8));

    RecordingReporter said;
    scoof::robot::report(*result, plan, said);
    EXPECT_TRUE(said.said(ReportLevel::info, "-0.00500000 USDT of funding received, 1 payments"));
}

TEST(BacktestRunnerTest, TheReportSaysWhatCameOfIt) {
    const TradingPlan plan = plan_with();
    RecordingReporter quiet;
    const auto result = scoof::robot::run_plan(plan, perp_alone(), {.deposits = {thousand()}}, five_trades(), quiet);
    ASSERT_TRUE(result);

    RecordingReporter said;
    scoof::robot::report(*result, plan, said);
    const std::vector<std::string> lines = said.lines(ReportLevel::info);
    EXPECT_TRUE(said.lines(ReportLevel::error).empty());
    ASSERT_GE(lines.size(), 5u);
    EXPECT_EQ(lines[0], "backtest of SOLUSDT-PERP.BINANCE: 5 items replayed, 1970-01-01 00:00:01 to 1970-01-01 00:00:05");
    EXPECT_EQ(lines[1], "orders: 1 submitted, 1 fills");
    EXPECT_EQ(lines[2], "risk: 1 checked, 0 denied");
    EXPECT_TRUE(said.said(ReportLevel::info, "position SOLUSDT-PERP.BINANCE: long 0.500"));
    EXPECT_TRUE(said.said(ReportLevel::info, "BINANCE: 1 orders, 0 rejected, 1 fills"));
    EXPECT_TRUE(said.said(ReportLevel::info, "USDT after fees, max drawdown"));

    // It bought and held: no round trip closed, one is open, listed as a detail; and the
    // account's worth is told from where it began.
    EXPECT_TRUE(said.said(ReportLevel::info, "trades: none closed"));
    EXPECT_TRUE(said.said(ReportLevel::info, "1 still open at the end, not counted"));
    EXPECT_EQ(said.lines(ReportLevel::detail).size(), 1u);
    EXPECT_TRUE(said.said(ReportLevel::detail, "#1 long 0.500 SOLUSDT-PERP.BINANCE"));
    EXPECT_TRUE(said.said(ReportLevel::detail, "still open"));
    EXPECT_TRUE(said.said(ReportLevel::info, "equity in USDT: 1000.00000000 to "));
}

namespace {
    using scoof::BookSide;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::QuoteTick;
    using namespace std::chrono_literals;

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

    using BookUpdates = scoof::sim::BookQuoteSource<Updates, QuoteTick, scoof::TradeTick, scoof::Bar, OrderBookDeltas, scoof::FundingRate>;

    // The book of PERP before its first trade, bid 99.90 and ask 100.10, then its best ask
    // lifted to 100.20: prices in cents, sizes in thousandths.
    std::unique_ptr<BacktestData> a_book() {
        const auto perp = *scoof::InstrumentId::from(PERP);
        const auto level = [](const BookSide side, const std::int64_t price) { return OrderBookDelta::update(side, Price<>(price, 2), Quantity<>(5000, 3)); };
        std::vector<OrderBookDeltas> updates;
        updates.push_back(*OrderBookDeltas::from(perp, 2, 3, {level(BookSide::Bid, 9990), level(BookSide::Ask, 10010), level(BookSide::Ask, 10020)}, true, 1, 500ms, 500ms));
        updates.push_back(*OrderBookDeltas::from(perp, 2, 3, {OrderBookDelta::remove(BookSide::Ask, Price<>(10010, 2))}, false, 2, 2500ms, 2500ms));
        return std::make_unique<BookUpdates>(Updates(std::move(updates)));
    }

    // Counts the book updates and quotes of PERP it is given, trading nothing.
    class BookWatcher final: public scoof::robot::RobotStrategy {
    public:
        BookWatcher(const scoof::robot::RobotContext context, int& books, int& quotes):
            scoof::robot::RobotStrategy("bookwatcher", context),
            _books(books),
            _quotes(quotes) {}

    protected:
        void on_start() override {
            EXPECT_TRUE(subscribe<OrderBookDeltas>(PERP));
            EXPECT_TRUE(subscribe<QuoteTick>(PERP));
        }

        void on_book(const OrderBookDeltas&) override {
            ++_books;
        }

        void on_quote(const QuoteTick&) override {
            ++_quotes;
        }

    private:
        int& _books;
        int& _quotes;
    };
}

TEST(BacktestRunnerTest, WithABookOrdersFillAtItsQuotesNotAtTheLastTrade) {
    // Trades alone: the market order fills at the trade it was sent on, 100.00.
    RecordingReporter said;
    const auto trades_only = scoof::robot::run_plan(plan_with(), perp_alone(), {.deposits = {thousand()}}, five_trades(), said);
    ASSERT_TRUE(trades_only);
    ASSERT_EQ(trades_only->fills.size(), 1u);
    EXPECT_EQ(trades_only->fills[0].last_price, Price<>(10000, 2));

    // With the book replayed, its best ask is what a buyer pays: 100.10, the spread crossed.
    std::vector<std::unique_ptr<BacktestData>> data;
    data.push_back(a_book());
    for (auto& source: five_trades()) {
        data.push_back(std::move(source));
    }
    const auto with_book = scoof::robot::run_plan(plan_with(), perp_alone(), {.deposits = {thousand()}}, std::move(data), said);
    ASSERT_TRUE(with_book) << with_book.error().detail;
    ASSERT_EQ(with_book->fills.size(), 1u);
    EXPECT_EQ(with_book->fills[0].last_price, Price<>(10010, 2));
    EXPECT_EQ(with_book->items, 5u + 2u + 2u); // the trades, the book's updates, and a quote of each
}

TEST(BacktestRunnerTest, AStrategyIsGivenTheBookAndTheQuotesMadeOfIt) {
    int books = 0;
    int quotes = 0;
    StrategyRegistry watching;
    ASSERT_TRUE(watching.add(scoof::robot::StrategyFactory{
        .name = "bookwatcher",
        .about = "counts book updates",
        .params = {},
        .needs = [](const scoof::robot::StrategyValues&) -> std::expected<scoof::robot::StrategyNeeds, scoof::robot::OptionError> {
            return scoof::robot::StrategyNeeds{.instruments = {*scoof::InstrumentId::from(PERP)}};
        },
        .make = [&](const scoof::robot::RobotContext context, const scoof::robot::StrategyValues&, scoof::robot::Reporter&) -> std::unique_ptr<scoof::robot::RobotStrategy> {
            return std::make_unique<BookWatcher>(context, books, quotes);
        },
    }));
    const auto plan = scoof::robot::plan_of({}, PERP, watching);
    ASSERT_TRUE(plan) << plan.error().detail;

    std::vector<std::unique_ptr<BacktestData>> data;
    data.push_back(a_book());
    RecordingReporter said;
    const auto result = scoof::robot::run_plan(*plan, perp_alone(), {}, std::move(data), said);
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(books, 2);
    EXPECT_EQ(quotes, 2); // the top changed with each
}
