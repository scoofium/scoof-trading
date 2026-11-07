#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/risk/RiskEngine.h"
#include "engine/time/ManualClock.h"
#include "model/account/AccountBalance.h"
#include "model/instrument/CurrencyPair.h"
#include "model/order/OrderParams.h"
#include "support/execution_support.h"

namespace {
    using scoof::ExecutionEngine;
    using scoof::ExecutionEngineError;
    using scoof::Money;
    using scoof::Order;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::RiskConfig;
    using scoof::RiskDenial;
    using scoof::RiskEngine;
    using scoof::RiskLimits;
    using scoof::TradingState;
    using scoof::test::accepted;
    using scoof::test::canceled;
    using scoof::test::order;
    using scoof::test::ScriptedClient;
    using scoof::test::usdt;
    using namespace std::chrono_literals;

    constexpr std::string_view ETH_PERPETUAL = "ETHUSDT-LINEAR.BYBIT"; // prices at 0.01, sizes at 0.001; 0.01 to 100 an order, 50 a market one, worth 5 USDT at least

    scoof::ClientOrderId id_of(const std::string_view id) {
        return *scoof::ClientOrderId::from(id);
    }

    class RiskEngineTest: public testing::Test {
    protected:
        void SetUp() override {
            const auto spec = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(ETH_PERPETUAL), Price<>(1, 2), Quantity<>(1, 3), Quantity<>(10, 3),
                                                           Quantity<>(100000, 3), Money<>(5, 0), Quantity<>(50000, 3));
            instruments.add(scoof::Instrument(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "ETH"), usdt(), usdt())));
            auto made = std::make_unique<ScriptedClient>("BYBIT", "BYBIT", log);
            bybit = made.get();
            ASSERT_TRUE(execution.register_client(std::move(made)));
            ASSERT_TRUE(execution.start());
        }

        // A risk engine held to `config`, that takes `reference` for the price of every instrument.
        RiskEngine& risk_with(RiskConfig config = {}) {
            risk.emplace(execution, instruments, clock, std::move(config), [this](const scoof::InstrumentId&) { return reference; });
            return *risk;
        }

        std::expected<void, ExecutionEngineError> submit(Order made) {
            return execution.submit(std::move(made), "alpha");
        }

        // A buy of ETH_PERPETUAL: of `quantity` thousandths, a limit at `price` hundredths if given.
        Order eth(const std::string_view id, const std::uint64_t quantity, const std::optional<std::int64_t> price = std::nullopt) const {
            const auto& spec = scoof::spec_of(*instruments.find(ETH_PERPETUAL));
            return *Order::from(spec,
                                scoof::OrderParams{.client_order_id = id_of(id), .side = OrderSide::Buy, .type = price ? scoof::OrderType::Limit : scoof::OrderType::Market,
                                                   .quantity = Quantity<>(quantity, 3), .price = price ? std::optional(Price<>(*price, 2)) : std::nullopt},
                                0ms);
        }

        // Submits `id`, which the venue takes and fills whole at `price` tenths.
        void trade(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::int64_t price, const std::int64_t commission = 0) {
            ASSERT_TRUE(submit(order(instruments, id, side, quantity, price)));
            ASSERT_TRUE(bybit->report(accepted(id)));
            ASSERT_TRUE(bybit->report(scoof::test::fill(id, std::format("t-{}", id), side, quantity, price, commission)));
        }

        // The reason `made` is denied for, if it is.
        std::optional<RiskDenial> denial(Order made) {
            const auto submitted = submit(std::move(made));
            if (submitted) {
                return std::nullopt;
            }
            EXPECT_EQ(submitted.error(), ExecutionEngineError::RiskDenied);
            return risk->last_denial();
        }

        std::optional<RiskDenial> denial(const scoof::ModifyOrder& command) {
            const auto modified = execution.modify(command);
            if (modified) {
                return std::nullopt;
            }
            EXPECT_EQ(modified.error(), ExecutionEngineError::RiskDenied);
            return risk->last_denial();
        }

        scoof::ManualClock clock{100ms};
        scoof::Instruments instruments = scoof::test::instruments();
        ExecutionEngine execution{instruments, clock};
        std::vector<std::string> log;
        ScriptedClient* bybit = nullptr;
        std::optional<Price<>> reference = Price<>(650000, 1); // 65000.0
        std::optional<RiskEngine> risk;                         // after the execution engine: gone first
    };
}

namespace {
    // A spot pair, at prices of 0.1 and sizes of 0.000001 BTC.
    constexpr std::string_view BTC_SPOT = "BTCUSDT-SPOT.BYBIT";

    class SpotRiskTest: public RiskEngineTest {
    protected:
        void SetUp() override {
            RiskEngineTest::SetUp();
            const auto spec = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(BTC_SPOT), Price<>(1, 1), Quantity<>(1, 6), Quantity<>(1, 6));
            instruments.add(scoof::Instrument(*scoof::CurrencyPair::from(spec, btc, usdt())));
            execution.set_reference_prices([this](const scoof::InstrumentId&) { return reference; });
            risk_with();
        }

        // An order of BTC_SPOT of `quantity` millionths, a limit at `price` tenths if given,
        // made now, as a strategy makes it.
        Order spot(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::optional<std::int64_t> price = std::nullopt) const {
            return *Order::from(scoof::spec_of(*instruments.find(BTC_SPOT)),
                                scoof::OrderParams{.client_order_id = id_of(id), .side = side, .type = price ? scoof::OrderType::Limit : scoof::OrderType::Market,
                                                   .quantity = Quantity<>(quantity, 6), .price = price ? std::optional(Price<>(*price, 1)) : std::nullopt,
                                                   .time_in_force = price ? scoof::TimeInForce::GoodTillCancel : scoof::TimeInForce::ImmediateOrCancel},
                                clock.now());
        }

        // The venue reports `total` of `currency`, `locked` of it in orders, in hundred-millionths.
        void balance(const scoof::Currency& currency, const std::int64_t total, const std::int64_t locked = 0) {
            const std::vector balances{*scoof::AccountBalance::from_total_locked(currency, Money<>(total, 8), Money<>(locked, 8))};
            ASSERT_TRUE(bybit->report(balances));
        }

        const scoof::Currency btc = *scoof::Currency::from(8, "BTC");
    };
}

TEST_F(SpotRiskTest, ASellOfAPairTakesNoMoreThanIsHeld) {
    EXPECT_EQ(denial(spot("s0", OrderSide::Sell, 1)), RiskDenial::NotHeld) << "nothing is held";
    EXPECT_EQ(denial(order(instruments, "p1", OrderSide::Sell, 1000, 650000)), std::nullopt) << "a contract may go short";

    balance(btc, 1000000); // 0.01 BTC
    EXPECT_EQ(denial(spot("s1", OrderSide::Sell, 10001, 660000)), RiskDenial::NotHeld);
    EXPECT_EQ(denial(spot("s2", OrderSide::Sell, 6000, 660000)), std::nullopt);
    // What the open sell may take is not there to sell again.
    EXPECT_EQ(denial(spot("s3", OrderSide::Sell, 4001)), RiskDenial::NotHeld);
    EXPECT_EQ(denial(spot("s4", OrderSide::Sell, 4000)), std::nullopt);
    EXPECT_EQ(denial({.client_order_id = id_of("s2"), .quantity = Quantity<>(6001, 6)}), RiskDenial::NotHeld);
    EXPECT_EQ(risk->stats().denials(RiskDenial::NotHeld), 4u);
}

TEST_F(SpotRiskTest, ABuyOfAPairCostsNoMoreThanTheFreeBalanceCanPay) {
    EXPECT_EQ(denial(spot("b0", OrderSide::Buy, 100000000)), std::nullopt) << "with no balance known, the venue checks it";
    ASSERT_TRUE(execution.cancel(id_of("b0")));
    ASSERT_TRUE(bybit->report(canceled("b0")));

    clock.advance_by(1ms);
    balance(usdt(), 1000'00000000, 100'00000000); // 900 free
    EXPECT_EQ(denial(spot("b1", OrderSide::Buy, 10000, 650000)), std::nullopt); // 650
    // The open buy, sent since the balance came, is not in what it has locked yet.
    EXPECT_EQ(denial(spot("b2", OrderSide::Buy, 4000, 650000)), RiskDenial::NotAffordable); // 650 + 260
    EXPECT_EQ(denial(spot("b3", OrderSide::Buy, 3000)), std::nullopt);                      // 650 + 195, at the reference

    // A balance reported since has the open buys locked: they cost no more.
    clock.advance_by(1ms);
    balance(usdt(), 1000'00000000, 945'00000000); // 55 free
    EXPECT_EQ(denial(spot("b4", OrderSide::Buy, 800, 650000)), std::nullopt);       // 52
    EXPECT_EQ(denial(spot("b5", OrderSide::Buy, 100, 650000)), RiskDenial::NotAffordable); // 52 + 6.5
}

TEST_F(SpotRiskTest, AReserveOfTheQuoteCurrencyIsNotSpent) {
    ASSERT_TRUE(execution.set_reserve("BYBIT", "USDT", Money<>(500, 0)));
    balance(usdt(), 900'00000000); // 400 the strategies'
    EXPECT_EQ(denial(spot("b1", OrderSide::Buy, 10000, 650000)), RiskDenial::NotAffordable);
    EXPECT_EQ(denial(spot("b2", OrderSide::Buy, 6000, 650000)), std::nullopt); // 390
}

TEST_F(SpotRiskTest, AModifyThatMakesABuyCostMoreIsChecked) {
    balance(usdt(), 700'00000000);
    ASSERT_TRUE(submit(spot("b1", OrderSide::Buy, 10000, 650000))); // 650
    EXPECT_EQ(denial({.client_order_id = id_of("b1"), .price = Price<>(710000, 1)}), RiskDenial::NotAffordable);
    EXPECT_EQ(denial({.client_order_id = id_of("b1"), .price = Price<>(690000, 1)}), std::nullopt);
    EXPECT_EQ(denial({.client_order_id = id_of("b1"), .quantity = Quantity<>(11000, 6)}), RiskDenial::NotAffordable);
}

TEST_F(SpotRiskTest, ABuyWithNoPriceToValueItAtIsDenied) {
    balance(usdt(), 700'00000000);
    reference.reset();
    EXPECT_EQ(denial(spot("b1", OrderSide::Buy, 1000)), RiskDenial::NoReferencePrice);
}

TEST_F(RiskEngineTest, ChecksTheExecutionEnginesOrdersForAsLongAsItLives) {
    EXPECT_EQ(execution.pre_trade_check(), nullptr);
    risk_with();
    EXPECT_EQ(execution.pre_trade_check(), &*risk);
    ASSERT_TRUE(submit(order(instruments, "o1", OrderSide::Buy, 1000, 650000)));
    EXPECT_EQ(risk->stats().checked, 1u);
    EXPECT_EQ(risk->stats().denied, 0u);

    risk.reset();
    EXPECT_EQ(execution.pre_trade_check(), nullptr);
    ASSERT_TRUE(submit(order(instruments, "o2", OrderSide::Buy, 1000, 650000)));
    EXPECT_EQ(log, (std::vector<std::string>{"submit o1", "submit o2"}));
}

TEST_F(RiskEngineTest, HaltedDeniesEverythingButCancels) {
    RiskEngine& checks = risk_with();
    std::vector<std::string> heard;
    checks.set_listener({
        .on_denied = [&](const Order& denied, const RiskDenial reason) { heard.push_back(std::format("{} denied: {}", denied.client_order_id().value(), to_string(reason))); },
        .on_state = [&](const TradingState state) { heard.push_back(std::format("state {}", state)); },
    });
    ASSERT_TRUE(submit(order(instruments, "o1", OrderSide::Buy, 1000, 650000)));
    ASSERT_TRUE(bybit->report(accepted("o1")));

    checks.set_trading_state(TradingState::Halted);
    EXPECT_EQ(denial(order(instruments, "o2", OrderSide::Sell, 1000)), RiskDenial::Halted);
    EXPECT_EQ(execution.order(id_of("o2")), nullptr); // not kept
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .price = Price<>(649000, 1)}), RiskDenial::Halted);
    ASSERT_TRUE(execution.cancel(id_of("o1")));

    EXPECT_EQ(log, (std::vector<std::string>{"submit o1", "cancel o1"}));
    EXPECT_EQ(heard, (std::vector<std::string>{"state halted", "o2 denied: trading halted", "o1 denied: trading halted"}));
    EXPECT_EQ(checks.stats().denials(RiskDenial::Halted), 2u);
    EXPECT_EQ(execution.stats().orders, 1u);
}

TEST_F(RiskEngineTest, ReducingLetsThroughOnlyWhatShrinksThePosition) {
    RiskEngine& checks = risk_with();
    checks.set_trading_state(TradingState::Reducing);
    EXPECT_EQ(denial(order(instruments, "b1", OrderSide::Buy, 1000, 650000)), RiskDenial::NotReducing); // flat: nothing to reduce

    checks.set_trading_state(TradingState::Active);
    trade("open", OrderSide::Buy, 1000, 650000);
    checks.set_trading_state(TradingState::Reducing);
    EXPECT_EQ(denial(order(instruments, "b1", OrderSide::Buy, 1)), RiskDenial::NotReducing);
    ASSERT_TRUE(submit(order(instruments, "s1", OrderSide::Sell, 400, 660000)));
    EXPECT_EQ(denial(order(instruments, "s2", OrderSide::Sell, 700)), RiskDenial::NotReducing); // with s1, it would go short
    ASSERT_TRUE(submit(order(instruments, "s2", OrderSide::Sell, 600)));

    EXPECT_EQ(denial({.client_order_id = id_of("s1"), .quantity = Quantity<>(500, 3)}), RiskDenial::NotReducing);
    EXPECT_EQ(denial({.client_order_id = id_of("s1"), .quantity = Quantity<>(300, 3)}), std::nullopt); // shrinking is fine
}

TEST_F(RiskEngineTest, HoldsOrdersToTheInstrumentsOwnLimits) {
    risk_with();
    reference = Price<>(300000, 2); // 3000.00
    EXPECT_EQ(denial(eth("e1", 9, 300000)), RiskDenial::BelowMinQuantity);
    EXPECT_EQ(denial(eth("e1", 100001, 300000)), RiskDenial::AboveMaxQuantity);
    EXPECT_EQ(denial(eth("e1", 10, 30000)), RiskDenial::BelowMinNotional); // 0.01 at 300.00: 3 USDT
    EXPECT_EQ(denial(eth("e1", 10)), std::nullopt);                         // at the reference price: 30 USDT

    reference.reset();
    EXPECT_EQ(denial(eth("e2", 10)), std::nullopt); // no value to check; the venue will
}

TEST_F(RiskEngineTest, HoldsAMarketOrderToTheInstrumentsLowerMaximumForOne) {
    risk_with();
    reference = Price<>(300000, 2); // 3000.00
    // An order allowed is submitted, so each is of an id of its own.
    EXPECT_EQ(denial(eth("m1", 50001)), RiskDenial::AboveMaxMarketQuantity);
    EXPECT_EQ(denial(eth("m2", 50000)), std::nullopt);
    EXPECT_EQ(denial(eth("l1", 100001, 300000)), RiskDenial::AboveMaxQuantity);
    EXPECT_EQ(denial(eth("l2", 50001, 300000)), std::nullopt) << "a limit order is held to the higher maximum";

    // A stop-market order trades as a market one once it triggers.
    const auto& spec = scoof::spec_of(*instruments.find(ETH_PERPETUAL));
    const auto stop = [&](const std::string_view id, const std::uint64_t quantity) {
        return *Order::from(spec, scoof::OrderParams{.client_order_id = id_of(id), .side = OrderSide::Buy, .type = scoof::OrderType::StopMarket,
                                                     .quantity = Quantity<>(quantity, 3), .trigger_price = Price<>(310000, 2)}, 0ms);
    };
    EXPECT_EQ(denial(stop("s1", 50001)), RiskDenial::AboveMaxMarketQuantity);
    EXPECT_EQ(denial(stop("s2", 50000)), std::nullopt);
}

TEST_F(RiskEngineTest, LimitsTheSizeAndWorthOfAnOrder) {
    risk_with({.limits = {.max_order_quantity = Quantity<>(2, 0), .max_order_notional = Money<>(100000, 0)}});
    EXPECT_EQ(denial(order(instruments, "o1", OrderSide::Buy, 2000, 400000)), std::nullopt); // 80000
    EXPECT_EQ(denial(order(instruments, "o2", OrderSide::Buy, 2001, 400000)), RiskDenial::OrderQuantityLimit);
    EXPECT_EQ(denial(order(instruments, "o2", OrderSide::Buy, 1600, 650000)), RiskDenial::OrderNotionalLimit); // 104000
    EXPECT_EQ(denial(order(instruments, "o2", OrderSide::Sell, 1600)), RiskDenial::OrderNotionalLimit);       // at the reference price
    EXPECT_EQ(denial(order(instruments, "o2", OrderSide::Sell, 1000)), std::nullopt);

    reference.reset();
    EXPECT_EQ(denial(order(instruments, "o3", OrderSide::Sell, 1000)), RiskDenial::NoReferencePrice);
    EXPECT_EQ(denial(order(instruments, "o3", OrderSide::Sell, 1000, 650000)), std::nullopt); // its own price will do
}

TEST_F(RiskEngineTest, LimitsWhatThePositionCouldComeToWithTheOpenOrdersOnItsSide) {
    risk_with({.limits = {.max_position_quantity = Quantity<>(2, 0)}});
    trade("open", OrderSide::Buy, 1000, 650000);
    ASSERT_TRUE(submit(order(instruments, "b1", OrderSide::Buy, 500, 640000)));
    ASSERT_TRUE(submit(order(instruments, "b2", OrderSide::Buy, 500, 640000))); // 2.000 if both fill
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1, 640000)), RiskDenial::PositionLimit);

    ASSERT_TRUE(submit(order(instruments, "s1", OrderSide::Sell, 3000, 660000))); // short 2.000 if it fills
    EXPECT_EQ(denial(order(instruments, "s2", OrderSide::Sell, 1, 660000)), RiskDenial::PositionLimit);

    ASSERT_TRUE(bybit->report(accepted("b1")));
    ASSERT_TRUE(bybit->report(canceled("b1")));
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1, 640000)), std::nullopt);
}

TEST_F(RiskEngineTest, AnInstrumentsOwnLimitsReplaceTheDefaults) {
    RiskConfig config{.limits = {.max_order_quantity = Quantity<>(1, 3)}};
    config.instrument_limits.emplace(scoof::test::btc_perpetual(), RiskLimits{.max_position_notional = Money<>(130000, 0)});
    risk_with(std::move(config));
    reference = Price<>(300000, 2);
    EXPECT_EQ(denial(order(instruments, "b1", OrderSide::Buy, 2000, 650000)), std::nullopt); // 130000; no limit on the order
    EXPECT_EQ(denial(order(instruments, "b2", OrderSide::Buy, 1, 650000)), RiskDenial::PositionLimit);
    EXPECT_EQ(denial(eth("e1", 20, 300000)), RiskDenial::OrderQuantityLimit);
}

TEST_F(RiskEngineTest, LimitsTheOpenOrdersOfAnInstrumentAndOfAll) {
    risk_with({.limits = {.max_open_orders = 2}, .max_open_orders = 3});
    reference = Price<>(300000, 2);
    ASSERT_TRUE(submit(order(instruments, "b1", OrderSide::Buy, 1000, 640000)));
    ASSERT_TRUE(submit(order(instruments, "b2", OrderSide::Buy, 1000, 640000)));
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1000, 640000)), RiskDenial::OpenOrdersLimit);
    EXPECT_EQ(denial(eth("e1", 10, 300000)), std::nullopt);
    EXPECT_EQ(denial(eth("e2", 10, 300000)), RiskDenial::OpenOrdersLimit); // the fourth of all

    ASSERT_TRUE(bybit->report(accepted("b1")));
    ASSERT_TRUE(bybit->report(canceled("b1")));
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1000, 640000)), std::nullopt);
}

TEST_F(RiskEngineTest, KeepsPricesWithinTheBandAroundTheReference) {
    risk_with({.max_price_deviation_bps = 100}); // 1% of 65000.0: 650.0
    EXPECT_EQ(denial(order(instruments, "b1", OrderSide::Buy, 1000, 656500)), std::nullopt);
    EXPECT_EQ(denial(order(instruments, "b2", OrderSide::Buy, 1000, 656501)), RiskDenial::PriceBand);
    EXPECT_EQ(denial(order(instruments, "s1", OrderSide::Sell, 1000, 643500)), std::nullopt);
    EXPECT_EQ(denial(order(instruments, "s2", OrderSide::Sell, 1000, 643499)), RiskDenial::PriceBand);
    EXPECT_EQ(denial(order(instruments, "m1", OrderSide::Buy, 1000)), std::nullopt); // no price to bound

    EXPECT_EQ(denial({.client_order_id = id_of("b1"), .price = Price<>(660000, 1)}), RiskDenial::PriceBand);
    EXPECT_EQ(denial({.client_order_id = id_of("b1"), .price = Price<>(651000, 1)}), std::nullopt);

    reference.reset();
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1000, 650000)), RiskDenial::NoReferencePrice);
}

TEST_F(RiskEngineTest, TheRateOfSubmitsNeverHoldsBackAnOrderThatShrinksThePosition) {
    RiskEngine& checks = risk_with({.submit_rate = scoof::RateLimit{.count = 2, .interval = 1s}});
    trade("open", OrderSide::Buy, 1000, 650000); // the first of the two a second
    ASSERT_TRUE(submit(order(instruments, "b1", OrderSide::Buy, 1000, 640000)));
    EXPECT_EQ(denial(order(instruments, "b2", OrderSide::Buy, 1000, 640000)), RiskDenial::SubmitRate);

    // Out of the position, whatever the rate; but no further than out of it.
    ASSERT_TRUE(submit(order(instruments, "s1", OrderSide::Sell, 600, 660000)));
    EXPECT_EQ(denial(order(instruments, "s2", OrderSide::Sell, 401, 660000)), RiskDenial::SubmitRate); // with s1, it would go short

    // It counts in the rate all the same: after one that shrinks, one that opens, and no more.
    clock.advance_by(1s);
    ASSERT_TRUE(submit(order(instruments, "s3", OrderSide::Sell, 400, 660000)));
    ASSERT_TRUE(submit(order(instruments, "b3", OrderSide::Buy, 1000, 640000)));
    EXPECT_EQ(denial(order(instruments, "b4", OrderSide::Buy, 1000, 640000)), RiskDenial::SubmitRate);
    EXPECT_EQ(checks.stats().denials(RiskDenial::SubmitRate), 3u);
}

TEST_F(RiskEngineTest, LimitsTheRateOfSubmitsAndModifies) {
    risk_with({.submit_rate = scoof::RateLimit{.count = 2, .interval = 1s}, .modify_rate = scoof::RateLimit{.count = 1, .interval = 1s}});
    ASSERT_TRUE(submit(order(instruments, "o1", OrderSide::Buy, 1000, 650000)));
    ASSERT_TRUE(submit(order(instruments, "o2", OrderSide::Buy, 1000, 650000)));
    EXPECT_EQ(denial(order(instruments, "o3", OrderSide::Buy, 1000, 650000)), RiskDenial::SubmitRate);
    clock.advance_by(999ms);
    EXPECT_EQ(denial(order(instruments, "o3", OrderSide::Buy, 1000, 650000)), RiskDenial::SubmitRate);
    clock.advance_by(1ms); // the first two are a second old
    EXPECT_EQ(denial(order(instruments, "o3", OrderSide::Buy, 1000, 650000)), std::nullopt);
    EXPECT_EQ(denial(order(instruments, "o4", OrderSide::Buy, 1000, 650000)), std::nullopt);
    EXPECT_EQ(denial(order(instruments, "o5", OrderSide::Buy, 1000, 650000)), RiskDenial::SubmitRate);

    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .price = Price<>(649000, 1)}), std::nullopt);
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .price = Price<>(648000, 1)}), RiskDenial::ModifyRate);
    ASSERT_TRUE(execution.cancel(id_of("o1"))); // cancels are never held back
}

TEST_F(RiskEngineTest, AModifyIsCheckedForWhatItChanges) {
    RiskEngine& checks = risk_with({.limits = {.max_order_quantity = Quantity<>(1, 0)}});
    ASSERT_TRUE(submit(order(instruments, "o1", OrderSide::Buy, 1000, 650000)));
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .quantity = Quantity<>(1001, 3)}), RiskDenial::OrderQuantityLimit);
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .quantity = Quantity<>(5, 4)}), RiskDenial::InvalidTerms);
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .quantity = Quantity<>(9, 1)}), std::nullopt); // taken at the instrument's precision

    checks.set_config({.limits = {.max_order_quantity = Quantity<>(5, 1)}});
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .price = Price<>(649000, 1)}), std::nullopt); // the size is not what changes
    EXPECT_EQ(denial({.client_order_id = id_of("o1"), .quantity = Quantity<>(900, 3)}), RiskDenial::OrderQuantityLimit);
    EXPECT_EQ(log, (std::vector<std::string>{"submit o1", "modify o1", "modify o1"}));
}

TEST_F(RiskEngineTest, ALossBeyondTheLimitMovesTradingToReducingUntilReset) {
    RiskEngine& checks = risk_with({.loss_limits = {{.currency = usdt(), .max_loss = Money<>(100, 0)}}});
    std::vector<std::string_view> states;
    checks.set_listener({.on_state = [&](const TradingState state) { states.push_back(to_string(state)); }});

    trade("b1", OrderSide::Buy, 1000, 650000, 100000000); // 1 USDT of commission
    EXPECT_EQ(checks.pnl("USDT"), Money<>(-100000000, 8));
    trade("s1", OrderSide::Sell, 1000, 649100); // 90 lost
    EXPECT_EQ(checks.pnl("USDT"), Money<>(-9100000000, 8));
    EXPECT_EQ(checks.trading_state(), TradingState::Active);

    trade("b2", OrderSide::Buy, 1000, 650000);
    trade("s2", OrderSide::Sell, 1000, 649900); // 10 more: 101
    EXPECT_EQ(checks.trading_state(), TradingState::Reducing);
    EXPECT_EQ(checks.stats().loss_trips, 1u);
    EXPECT_EQ(denial(order(instruments, "b3", OrderSide::Buy, 1, 650000)), RiskDenial::NotReducing);

    // Back to active with the loss still counted: the next fill trips it again.
    checks.set_trading_state(TradingState::Active);
    trade("b3", OrderSide::Buy, 1, 650000);
    EXPECT_EQ(checks.trading_state(), TradingState::Reducing);
    EXPECT_EQ(checks.stats().loss_trips, 2u);

    checks.reset_loss();
    checks.set_trading_state(TradingState::Active);
    EXPECT_EQ(checks.pnl("USDT"), std::nullopt);
    trade("b4", OrderSide::Buy, 1, 650000);
    EXPECT_EQ(checks.trading_state(), TradingState::Active);
    EXPECT_EQ(states, (std::vector<std::string_view>{"reducing", "active", "reducing", "active"}));

    checks.reset();
    EXPECT_EQ(checks.stats().checked, 0u);
    EXPECT_EQ(checks.last_denial(), std::nullopt);
}

TEST_F(RiskEngineTest, APositionTheVenueResetsMakesNoProfitOrLoss) {
    RiskEngine& checks = risk_with();
    trade("b1", OrderSide::Buy, 1000, 650000);
    trade("s1", OrderSide::Sell, 500, 649000); // 50 lost
    EXPECT_EQ(checks.pnl("USDT"), Money<>(-500000, 4));

    ASSERT_TRUE(execution.reset_position({.instrument_id = scoof::test::btc_perpetual(), .side = scoof::PositionSide::Long, .quantity = Quantity<>(500, 3),
                                          .entry_price = Price<>(640000, 1), .ts_venue = 5ms, .ts_local = 5ms}));
    trade("s2", OrderSide::Sell, 500, 640000); // even, at the venue's entry price
    EXPECT_EQ(checks.pnl("USDT"), Money<>(-500000, 4));
}
