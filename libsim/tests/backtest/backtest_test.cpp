#include <gtest/gtest.h>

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
            at(now() + 5s, [this] { timer_fired = now(); });
        }

        void on_quote(const QuoteTick& quote) override {
            seen.push_back(std::format("quote {} at {}", quote.bid().raw(), quote.ts_event().count()));
            if (!_entered) {
                _entered = true;
                if (const auto bought = market(btc(), OrderSide::Buy, Quantity<>(100, 3)); !bought) {
                    refused = bought.error();
                }
            }
        }

        void on_trade(const TradeTick& trade) override {
            seen.push_back(std::format("trade {} at {}", trade.price().raw(), trade.ts_event().count()));
        }

        void on_order_event(const Order& order, const OrderEvent& event) override {
            const auto* fill = std::get_if<scoof::OrderFilled>(&event);
            if (fill != nullptr && order.side() == OrderSide::Buy) {
                static_cast<void>(limit(btc(), OrderSide::Sell, fill->last_quantity, fill->last_price + Price<>(1000, 1)));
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
            backtest.add_venue("BYBIT", {.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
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
    EXPECT_EQ(result.fills[0].last_price, Price<>(650005, 1));
    EXPECT_EQ(result.fills[0].ts_event, 2s);
    EXPECT_EQ(result.fills[1].last_price, Price<>(651005, 1));
    EXPECT_EQ(result.fills[1].ts_event, 4s);

    ASSERT_EQ(result.positions.size(), 1u);
    EXPECT_FALSE(result.positions[0].is_open());
    EXPECT_EQ(result.positions[0].realized_pnl(), Money<>(100000, 4)); // 10.0
    ASSERT_EQ(result.venues.size(), 1u);
    EXPECT_EQ(result.venues[0].balances.at("USDT"), Money<>(1001000000000, 8));
    EXPECT_EQ(result.venues[0].max_drawdowns.at("USDT"), Money<>(0, 8));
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
        EXPECT_EQ(a.fills[i].ts_event, b.fills[i].ts_event);
    }
    EXPECT_EQ(a.venues[0].balances, b.venues[0].balances);
}

TEST(Backtest, TheRiskEngineChecksTheStrategysOrders) {
    TakeProfitRun run(scoof::RiskConfig{.limits = {.max_order_quantity = Quantity<>(50, 3)}});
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
