#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "engine/strategy/Strategy.h"
#include "model/bar/Bar.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/backtest/EquityPoint.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::Bar;
    using scoof::Money;
    using scoof::Order;
    using scoof::OrderEvent;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::test::BTC_PERPETUAL;
    using scoof::sim::test::btc;
    using scoof::sim::test::quote;
    using scoof::sim::test::trade;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, Bar>;
    using Strategy = Backtest::Strategy;
    using Data = Backtest::Data;

    // Buys 0.1 at the market on the first quote it sees, then offers it 100.0 above what it paid.
    // Asks for the trades before it started, and sets a timer 5 seconds on.
    class TakeProfit final: public Strategy {
    public:
        explicit TakeProfit(const Backtest::Context context):
            Strategy("tp", context) {}

        std::vector<std::string> seen;
        std::optional<std::size_t> history;
        std::optional<std::chrono::milliseconds> timer_fired;
        std::optional<scoof::ExecutionEngineError> refused;

    protected:
        void on_start() override {
            subscribe<QuoteTick>(BTC_PERPETUAL);
            subscribe<TradeTick>(BTC_PERPETUAL);
            request<TradeTick>(BTC_PERPETUAL, {}, [this](const std::span<const TradeTick> trades) { history = trades.size(); });
            at(now() + 5s, [this] { timer_fired = now().since_epoch(); });
        }

        void on_quote(const QuoteTick& quote) override {
            seen.push_back(std::format("quote {} at {}", quote.bid().raw(), quote.ts_venue().since_epoch().count()));
            if (!_entered) {
                _entered = true;
                if (const auto bought = market(btc(), OrderSide::Buy, Quantity(100, 3)); !bought) {
                    refused = bought.error();
                }
            }
        }

        void on_trade(const TradeTick& trade) override {
            seen.push_back(std::format("trade {} at {}", trade.price().raw(), trade.ts_venue().since_epoch().count()));
        }

        void on_order_event(const Order& order, const OrderEvent& event) override {
            const auto* fill = std::get_if<scoof::OrderFilled>(&event);
            if (fill != nullptr && order.side() == OrderSide::Buy) {
                EXPECT_TRUE(limit(btc(), OrderSide::Sell, fill->last_quantity, fill->last_price + Price(1000, 1)).has_value());
            }
        }

    private:
        bool _entered = false;
    };

    // Two trades to warm up with, then quotes and a trade the take-profit offer fills on.
    std::vector<Data> market_data() {
        return {
            trade(650000, 1000, 0s),
            trade(650002, 1000, 1s),
            quote(650000, 650005, 2s), // bought at 65000.5, offered at 65100.5
            quote(650500, 650505, 3s),
            trade(651006, 1000, 4s), // through the offer
            quote(651000, 651005, 8s),
        };
    }

    // A backtest of TakeProfit over market_data(), from 2s to 10s, with 10000 USDT and no fees.
    struct TakeProfitRun final {
        explicit TakeProfitRun(std::optional<scoof::RiskConfig> risk = std::nullopt):
            backtest(scoof::sim::test::instruments(), {.start = 2s, .end = 10s, .risk = std::move(risk)}) {
            backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
            backtest.add_data(market_data());
            strategy = static_cast<TakeProfit*>(&backtest.add_strategy(std::make_unique<TakeProfit>(backtest.context())));
        }

        Backtest backtest;
        TakeProfit* strategy = nullptr;
    };
}

TEST(Backtest, RunsAStrategyOverThePastAsItWouldHaveRunLive) {
    TakeProfitRun run;
    const auto result = run.backtest.run();

    EXPECT_EQ(result.items, 6u);
    EXPECT_EQ(result.start, 2s);
    EXPECT_EQ(result.end, 10s);
    EXPECT_EQ(run.strategy->history, 2u); // the trades before it started, and none after
    EXPECT_EQ(run.strategy->timer_fired, 7s);
    EXPECT_EQ(run.strategy->seen, (std::vector<std::string>{"quote 650000 at 2000", "quote 650500 at 3000", "trade 651006 at 4000", "quote 651000 at 8000"}));

    ASSERT_EQ(result.fills.size(), 2u);
    EXPECT_EQ(result.fills[0].last_price, Price(650005, 1));
    EXPECT_EQ(result.fills[0].ts_venue, 2s);
    EXPECT_EQ(result.fills[1].last_price, Price(651005, 1));
    EXPECT_EQ(result.fills[1].ts_venue, 4s);

    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    EXPECT_EQ(result.positions[0].realized_pnl(), Money(100000, 4)); // 10.0
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].balances.at("USDT"), Money(1001000000000, 8));
    EXPECT_EQ(result.venues[0].max_drawdowns.at("USDT"), Money(0, 8));
}

TEST(Backtest, KeepsOnlyTheNewestItemsForHistoryRequests) {
    // Two trades come before the strategy starts and asks for them.
    for (const std::size_t kept: {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{3}}) {
        Backtest backtest(scoof::sim::test::instruments(), {.start = 2s, .end = 10s, .history = kept});
        backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
        backtest.add_data(market_data());
        const auto& strategy = static_cast<TakeProfit&>(backtest.add_strategy(std::make_unique<TakeProfit>(backtest.context())));

        EXPECT_EQ(backtest.run().items, 6u); // all of it replayed, whatever is kept
        EXPECT_EQ(strategy.history, std::min<std::size_t>(kept, 2)) << "keeping " << kept;
    }
}

TEST(Backtest, TheSameRunGivesTheSameResult) {
    TakeProfitRun first;
    TakeProfitRun second;
    const auto a = first.backtest.run();
    const auto b = second.backtest.run();
    ASSERT_EQ(a.fills.size(), b.fills.size());
    for (std::size_t i = 0; i < a.fills.size(); ++i) {
        EXPECT_EQ(a.fills[i].client_order_id, b.fills[i].client_order_id);
        EXPECT_EQ(a.fills[i].trade_id, b.fills[i].trade_id);
        EXPECT_EQ(a.fills[i].last_price, b.fills[i].last_price);
        EXPECT_EQ(a.fills[i].ts_venue, b.fills[i].ts_venue);
    }
    EXPECT_EQ(a.venues[0].balances, b.venues[0].balances);
}

TEST(Backtest, TheRiskEngineChecksTheStrategysOrders) {
    TakeProfitRun run(scoof::RiskConfig{.limits = {.max_order_quantity = Quantity(50, 3)}});
    ASSERT_NE(run.backtest.risk(), nullptr);
    const auto result = run.backtest.run();
    EXPECT_EQ(run.strategy->refused, scoof::ExecutionEngineError::RiskDenied);
    EXPECT_TRUE(result.fills.empty());
    ASSERT_TRUE(result.risk);
    EXPECT_EQ(result.risk->denials(scoof::RiskDenial::OrderQuantityLimit), 1u);
}

TEST(Backtest, SourcesAreMergedInTimeOrderTheFirstAddedFirstAtOneTime) {
    Backtest backtest(scoof::sim::test::instruments());
    backtest.add_venue("BYBIT");
    backtest.add_data(std::vector<Data>{quote(650000, 650005, 2s)});
    backtest.add_data(std::vector<Data>{trade(650003, 1000, 2s), quote(649990, 649995, 1s)}); // put in order
    auto& strategy = static_cast<TakeProfit&>(backtest.add_strategy(std::make_unique<TakeProfit>(backtest.context())));
    const auto result = backtest.run();
    EXPECT_EQ(result.start, 1s); // at the first item, without a start
    EXPECT_EQ(strategy.seen, (std::vector<std::string>{"quote 649990 at 1000", "quote 650000 at 2000", "trade 650003 at 2000"}));
}

namespace {
    // Buys 0.1 at the market on the first quote it sees, and keeps it.
    class BuyAndKeep final: public Strategy {
    public:
        explicit BuyAndKeep(const Backtest::Context context):
            Strategy("keep", context) {}

    protected:
        void on_start() override {
            subscribe<QuoteTick>(BTC_PERPETUAL);
        }

        void on_quote(const QuoteTick&) override {
            if (!_bought) {
                _bought = true;
                EXPECT_TRUE(market(btc(), OrderSide::Buy, Quantity(100, 3)).has_value());
            }
        }

    private:
        bool _bought = false;
    };

    // Quotes half a minute apart: bought at the first's ask, 65000.5; the bid then rises 20.0
    // by the minute, and is back where it was at the end.
    std::vector<Data> rise_and_return() {
        return {quote(650000, 650005, 0s), quote(650100, 650105, 30s), quote(650200, 650205, 60s), quote(650000, 650005, 90s)};
    }

    // The equity curve of BuyAndKeep over rise_and_return(), with 10000 USDT and no fees.
    std::vector<scoof::sim::EquityPoint> curve_of(const std::chrono::milliseconds equity_every) {
        Backtest backtest(scoof::sim::test::instruments(), {.equity_every = equity_every});
        backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
        backtest.add_data(rise_and_return());
        backtest.add_strategy(std::make_unique<BuyAndKeep>(backtest.context()));
        const auto result = backtest.run();
        EXPECT_EQ(result.venues.size(), 1u);
        return result.venues.empty() ? std::vector<scoof::sim::EquityPoint>{} : result.venues[0].equity;
    }
}

TEST(Backtest, TheEquityCurveCountsWhatOpenPositionsWouldMake) {
    const auto curve = curve_of(60s);
    // After the fill at the start, at the minute, and at the end: the half-minute quotes are
    // between samples.
    ASSERT_EQ(curve.size(), 3u);
    EXPECT_EQ(curve[0].ts, 0s);
    EXPECT_EQ(curve[0].currency, "USDT");
    EXPECT_EQ(curve[0].balance, Money(1000000000000, 8)); // nothing is settled while it holds
    EXPECT_EQ(curve[0].equity, Money(999995000000, 8));   // the spread, on 0.1: sold now it would get the bid
    EXPECT_EQ(curve[1].ts, 60s);
    EXPECT_EQ(curve[1].balance, Money(1000000000000, 8));
    EXPECT_EQ(curve[1].equity, Money(1000195000000, 8)); // the bid 19.5 above what it paid
    EXPECT_EQ(curve[2].ts, 90s);
    EXPECT_EQ(curve[2].equity, Money(999995000000, 8));
}

TEST(Backtest, WithNoIntervalTheCurveHasTheFillsAndTheEnds) {
    const auto curve = curve_of(0s);
    ASSERT_EQ(curve.size(), 2u);
    EXPECT_EQ(curve[0].ts, 0s);
    EXPECT_EQ(curve[1].ts, 90s);
}

TEST(Backtest, ARunsFillsAreToldAsRoundTripsAndItsEquityEndsAtItsBalance) {
    TakeProfitRun run;
    const auto result = run.backtest.run();

    // Bought at 65000.5 and sold at 65100.5: one trip, of 0.1, making 10.
    ASSERT_EQ(result.trades.size(), 1u);
    EXPECT_EQ(result.trades[0].side, scoof::PositionSide::Long);
    EXPECT_EQ(result.trades[0].quantity, Quantity(100, 3));
    EXPECT_EQ(result.trades[0].opened, 2s);
    EXPECT_EQ(result.trades[0].closed, 4s);
    EXPECT_EQ(result.trades[0].profit, Money(100000, 4));
    EXPECT_FALSE(result.trades[0].open);

    // Flat at the end, so what the account is worth is what it holds.
    ASSERT_EQ(result.venues.size(), 1u);
    const auto& curve = result.venues[0].equity;
    ASSERT_GE(curve.size(), 3u);
    EXPECT_EQ(curve.front().ts, 2s);
    EXPECT_EQ(curve.back().ts, 10s);
    EXPECT_EQ(curve.back().equity, result.venues[0].balances.at("USDT"));
    EXPECT_EQ(curve.back().balance, curve.back().equity);
}

namespace {
    using FundingBacktest = scoof::sim::Backtest<QuoteTick, TradeTick, scoof::FundingRate>;

    // Buys 0.1 at the market on the first quote it sees, and holds it.
    class Hold final: public FundingBacktest::Strategy {
    public:
        explicit Hold(const FundingBacktest::Context context):
            FundingBacktest::Strategy("hold", context) {}

        std::vector<std::chrono::milliseconds> rates_seen;

    protected:
        void on_start() override {
            subscribe<QuoteTick>(BTC_PERPETUAL);
            subscribe<scoof::FundingRate>(BTC_PERPETUAL);
        }

        void on_quote(const QuoteTick& /*quote*/) override {
            if (!_entered) {
                _entered = true;
                EXPECT_TRUE(market(btc(), OrderSide::Buy, Quantity(100, 3)).has_value());
            }
        }

        void on_funding(const scoof::FundingRate& funding) override {
            rates_seen.push_back(funding.funding_time().since_epoch());
        }

    private:
        bool _entered = false;
    };
}

TEST(Backtest, FundingIsChargedToTheVenuesAccountAndReachesTheStrategy) {
    FundingBacktest backtest(scoof::sim::test::instruments());
    backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    const auto rate = [](const std::int64_t ten_thousandths, const std::chrono::milliseconds at) {
        return scoof::FundingRate(btc(), scoof::Rate(ten_thousandths, 4), at, Price(650000, 1), at, at);
    };
    backtest.add_data(std::vector<FundingBacktest::Data>{quote(650000, 650005, 1s), rate(1, 2s), rate(-2, 3s)});
    auto& strategy = static_cast<Hold&>(backtest.add_strategy(std::make_unique<Hold>(backtest.context())));

    const auto result = backtest.run();
    EXPECT_EQ(strategy.rates_seen, (std::vector<std::chrono::milliseconds>{2s, 3s}));
    ASSERT_EQ(result.venues.size(), 1u);
    // A long of 0.1 at a mark of 65000.0: 0.65 paid at 0.01%, then 1.30 received at -0.02%.
    EXPECT_EQ(result.venues[0].funding.at("USDT"), Money(65000000, 8));
    EXPECT_EQ(result.venues[0].stats.funding_payments, 2u);
    EXPECT_EQ(result.venues[0].balances.at("USDT"), Money(1000065000000, 8));
    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_TRUE(result.positions[0].is_open());
}

TEST(Backtest, TheEquityCurveHasAPointAtEachFundingCharge) {
    FundingBacktest backtest(scoof::sim::test::instruments());
    backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    const auto rate = [](const std::chrono::milliseconds funding_time, const std::chrono::milliseconds at) {
        return scoof::FundingRate(btc(), scoof::Rate(1, 4), funding_time, Price(650000, 1), at, at);
    };
    // Bought at 1s; a settled rate at 2s; a forecast at 3s, charged at its time, 6s, on the way
    // to the quote at 8s.
    backtest.add_data(std::vector<FundingBacktest::Data>{quote(650000, 650005, 1s), rate(2s, 2s), rate(6s, 3s), quote(650000, 650005, 8s)});
    backtest.add_strategy(std::make_unique<Hold>(backtest.context()));

    const auto result = backtest.run();
    ASSERT_EQ(result.venues.size(), 1u);
    std::vector<std::chrono::milliseconds> times;
    for (const auto& point: result.venues[0].equity) {
        times.push_back(point.ts);
    }
    // The start and the fill share 1s; the end is the last item's.
    EXPECT_EQ(times, (std::vector<std::chrono::milliseconds>{1s, 2s, 6s, 8s}));
    // 0.65 paid at each: the balance falls by it at its point.
    EXPECT_EQ(result.venues[0].equity[1].balance, Money(999935000000, 8));
    EXPECT_EQ(result.venues[0].equity[2].balance, Money(999870000000, 8));
}

TEST(Backtest, FundingChargedAfterTheLastItemHasItsPointToo) {
    FundingBacktest backtest(scoof::sim::test::instruments(), {.end = 20s});
    backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    // Bought at 1s; a forecast at 3s, charged at its time, 6s, as the clock runs on to the end.
    backtest.add_data(std::vector<FundingBacktest::Data>{quote(650000, 650005, 1s),
                                                         scoof::FundingRate(btc(), scoof::Rate(1, 4), 6s, Price(650000, 1), 3s, 3s)});
    backtest.add_strategy(std::make_unique<Hold>(backtest.context()));

    const auto result = backtest.run();
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].stats.funding_payments, 1u);
    std::vector<std::chrono::milliseconds> times;
    for (const auto& point: result.venues[0].equity) {
        times.push_back(point.ts);
    }
    EXPECT_EQ(times, (std::vector<std::chrono::milliseconds>{1s, 6s, 20s}));
    EXPECT_EQ(result.venues[0].equity[1].balance, Money(999935000000, 8));
}
