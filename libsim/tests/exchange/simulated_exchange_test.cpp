#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ManualClock.h"
#include "sim/exchange/SimulatedExchange.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::ClientOrderId;
    using scoof::ExecutionEngine;
    using scoof::Money;
    using scoof::Order;
    using scoof::OrderEvent;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::TimeInForce;
    using scoof::sim::SimulatedExchange;
    using scoof::sim::SimulatedExchangeConfig;
    using scoof::sim::test::quote;
    using scoof::sim::test::trade;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    using Heard = std::vector<std::string>;

    // As "<id> accepted", "<id> filled <quantity>@<price>", "<id> rejected: <reason>", ..., in raw units.
    std::string describe(const Order& order, const OrderEvent& event) {
        return std::visit([&](const auto& concrete) {
            using T = std::decay_t<decltype(concrete)>;
            const auto id = order.client_order_id().value();
            if constexpr (std::is_same_v<T, scoof::OrderSubmitted>) {
                return std::format("{} submitted", id);
            } else if constexpr (std::is_same_v<T, scoof::OrderAccepted>) {
                return std::format("{} accepted", id);
            } else if constexpr (std::is_same_v<T, scoof::OrderRejected>) {
                return std::format("{} rejected: {}", id, concrete.reason);
            } else if constexpr (std::is_same_v<T, scoof::OrderTriggered>) {
                return std::format("{} triggered", id);
            } else if constexpr (std::is_same_v<T, scoof::OrderUpdated>) {
                return std::format("{} updated {}", id, concrete.quantity.raw());
            } else if constexpr (std::is_same_v<T, scoof::OrderCanceled>) {
                return std::format("{} canceled", id);
            } else if constexpr (std::is_same_v<T, scoof::OrderExpired>) {
                return std::format("{} expired", id);
            } else {
                return std::format("{} filled {}@{}", id, concrete.last_quantity.raw(), concrete.last_price.raw());
            }
        }, event);
    }

    class SimulatedExchangeTest: public testing::Test {
    protected:
        // Sets up the venue with `config`, and starts listening to every order.
        SimulatedExchange& venue_with(SimulatedExchangeConfig config = {}) {
            auto made = std::make_unique<SimulatedExchange>("BYBIT", instruments, clock, std::move(config));
            venue = made.get();
            EXPECT_TRUE(execution.register_client(std::move(made)));
            EXPECT_TRUE(execution.start());
            listening = execution.listen_all({.on_event = [this](const Order& order, const OrderEvent& event) {
                heard.push_back(describe(order, event));
                if (const auto* fill = std::get_if<scoof::OrderFilled>(&event)) {
                    fills.push_back(*fill);
                }
                if (on_event) {
                    on_event(order, event);
                }
            }});
            return *venue;
        }

        // An order of BTC_PERPETUAL of `quantity` thousandths; at `price` tenths for a limit.
        Order make(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::optional<std::int64_t> price = std::nullopt,
                   const bool reduce_only = false, const bool post_only = false) const {
            return *Order::from(scoof::sim::test::btc_spec(),
                                scoof::OrderParams{.client_order_id = *ClientOrderId::from(id),
                                                   .side = side,
                                                   .type = price ? OrderType::Limit : OrderType::Market,
                                                   .quantity = Quantity<>(quantity, 3),
                                                   .price = price ? std::optional(Price<>(*price, 1)) : std::nullopt,
                                                   .time_in_force = price ? TimeInForce::GoodTillCancel : TimeInForce::ImmediateOrCancel,
                                                   .post_only = post_only,
                                                   .reduce_only = reduce_only},
                                clock.now());
        }

        void submit(Order order) {
            ASSERT_TRUE(execution.submit(std::move(order), "alpha"));
        }

        [[nodiscard]]
        const Order& order(const std::string_view id) const {
            return *execution.order(*ClientOrderId::from(id));
        }

        scoof::ManualClock clock{1000ms};
        scoof::Instruments instruments = scoof::sim::test::instruments();
        ExecutionEngine execution{instruments, clock};
        SimulatedExchange* venue = nullptr;
        Heard heard;
        std::vector<scoof::OrderFilled> fills;
        std::function<void(const Order&, const OrderEvent&)> on_event;
        ExecutionEngine::Listening listening;
    };
}

TEST_F(SimulatedExchangeTest, FillsReachTheEngineChargedTheirFeesAndMoveTheAccount) {
    venue_with({.fees = {.maker_ppm = 200, .taker_ppm = 500}, .deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005)); // 65000.0 / 65000.5
    submit(make("b1", OrderSide::Buy, 100));
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 filled 100@650005"}));
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_EQ(fills[0].commission, Money<>(325002500, 8)); // 6500.05 at 0.05%: 3.250025
    EXPECT_EQ(fills[0].commission_currency.symbol(), "USDT");
    EXPECT_EQ(fills[0].liquidity_side, scoof::LiquiditySide::Taker);
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(999674997500, 8));

    submit(make("s1", OrderSide::Sell, 100, 651000));
    venue->process(trade(651001));
    EXPECT_EQ(heard.back(), "s1 filled 100@651000");
    EXPECT_EQ(fills.back().liquidity_side, scoof::LiquiditySide::Maker);
    // 9.95 made on 0.1 from 65000.5 to 65100.0, and 6510.0 at 0.02%, 1.302, paid
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(1000539797500, 8));
    EXPECT_FALSE(execution.position(scoof::sim::test::btc())->is_open());
    EXPECT_EQ(venue->stats().fills, 2u);
}

TEST_F(SimulatedExchangeTest, AFillTheAccountCannotHoldIsNoFillAndCancelsItsOrder) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005));
    // Nine thousand billion coins at 65000.5: more than a position's worth can be counted in.
    submit(make("b1", OrderSide::Buy, 9'000'000'000'000'000'000ULL));
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 canceled"}));
    EXPECT_TRUE(fills.empty());
    EXPECT_EQ(venue->stats().fills, 0u);
    EXPECT_EQ(venue->stats().fills_refused, 1u);
    EXPECT_EQ(venue->account().position(scoof::sim::test::btc()), nullptr);
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(1000000000000, 8)); // the deposit, untouched

    // The venue is left as it was: the next order of the id trades.
    submit(make("b2", OrderSide::Buy, 100));
    EXPECT_EQ(heard.back(), "b2 filled 100@650005");
}

TEST_F(SimulatedExchangeTest, CommandsReachTheVenueAfterTheLatency) {
    venue_with({.latency = 50ms});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));
    EXPECT_EQ(heard, Heard{"b1 submitted"});
    EXPECT_EQ(venue->in_flight(), 1u);

    clock.advance_to(1020ms);
    venue->process(quote(650010, 650015)); // the market moves meanwhile
    clock.advance_to(1050ms);
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 filled 100@650015"}));
    EXPECT_EQ(fills.at(0).ts_event, 1050ms);
    EXPECT_EQ(venue->in_flight(), 0u);
}

TEST_F(SimulatedExchangeTest, ACancelThatArrivesAfterTheFillIsTooLate) {
    venue_with({.latency = 50ms});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100, 649000));
    clock.advance_to(1050ms);
    ASSERT_TRUE(execution.cancel(*ClientOrderId::from("b1")));
    clock.advance_to(1060ms);
    venue->process(trade(648990)); // through it, before the cancel arrives
    clock.advance_to(1100ms);
    EXPECT_EQ(order("b1").status(), OrderStatus::Filled);
    EXPECT_EQ(venue->stats().cancels_too_late, 1u);
}

TEST_F(SimulatedExchangeTest, RefusalsCarryTheVenuesReason) {
    venue_with();
    venue->process(quote(650000, 650005));
    submit(make("p1", OrderSide::Buy, 100, 650005, false, true));
    submit(make("r1", OrderSide::Sell, 100, std::nullopt, true));
    EXPECT_EQ(order("p1").reject_reason(), "a post-only order would take liquidity");
    EXPECT_EQ(order("r1").reject_reason(), "a reduce-only order would not reduce the position");

    submit(make("b1", OrderSide::Buy, 100));
    submit(make("r2", OrderSide::Sell, 100, std::nullopt, true));
    EXPECT_EQ(order("r2").status(), OrderStatus::Filled);
    EXPECT_EQ(venue->stats().rejected, 2u);
}

TEST_F(SimulatedExchangeTest, AModifyIsAnsweredWithTheNewTerms) {
    venue_with();
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 1000, 649000));
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .quantity = Quantity<>(2, 0)}));
    EXPECT_EQ(heard.back(), "b1 updated 2000");
    EXPECT_EQ(order("b1").quantity(), Quantity<>(2000, 3));
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .price = Price<>(650010, 1)})); // into the market
    EXPECT_EQ(heard.back(), "b1 filled 2000@650005");
    EXPECT_EQ(order("b1").price(), Price<>(650010, 1));
}

TEST_F(SimulatedExchangeTest, AListenerMayTradeFromInsideAReportAndHearsItAfterwards) {
    venue_with();
    on_event = [&](const Order& order, const OrderEvent& event) {
        if (order.client_order_id().value() == "b1" && std::holds_alternative<scoof::OrderFilled>(event)) {
            ASSERT_TRUE(execution.submit(make("s1", OrderSide::Sell, 100, std::nullopt, true), "alpha")); // reduces what b1 bought
        }
    };
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 filled 100@650005", "s1 submitted", "s1 accepted", "s1 filled 100@650000"}));
    EXPECT_FALSE(venue->account().position(scoof::sim::test::btc())->is_open());
}

TEST_F(SimulatedExchangeTest, OtherVenuesDataAndOrdersAreNotItsOwn) {
    venue_with();
    const auto okx = *scoof::InstrumentId::from("BTC-USDT-SWAP.OKX");
    venue->process(scoof::QuoteTick(okx, 1, 3, 1, 2, 1, 1, 0ms, 0ms));
    EXPECT_EQ(venue->matcher(okx), nullptr);
}

namespace {
    // A funding rate of BTC_PERPETUAL of `rate` ten-thousandths, for `funding_time`, given at `at`.
    scoof::FundingRate funding(const std::int64_t rate, const std::chrono::milliseconds funding_time, const std::chrono::milliseconds at,
                               const std::optional<Price<>> mark = std::nullopt) {
        return scoof::FundingRate(scoof::sim::test::btc(), scoof::Rate<>(rate, 4), funding_time, mark, at, at);
    }
}

TEST_F(SimulatedExchangeTest, ASettledRateChargesTheOpenPositionOnceAtTheMarkPrice) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));

    // A long of 0.1 at a mark of 65000.0 pays 0.01%: 0.65.
    venue->process(funding(1, clock.now(), clock.now(), Price<>(650000, 1)));
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(999935000000, 8));
    EXPECT_EQ(venue->account().funding().at("USDT"), Money<>(-65000000, 8));
    EXPECT_EQ(venue->account().position(scoof::sim::test::btc())->funding(), Money<>(-65000000, 8));
    EXPECT_EQ(venue->stats().funding_payments, 1u);

    // The same funding time again, as a recording may repeat it, is charged already.
    venue->process(funding(1, clock.now(), clock.now(), Price<>(650000, 1)));
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(999935000000, 8));
    EXPECT_EQ(venue->stats().funding_payments, 1u);
}

TEST_F(SimulatedExchangeTest, AShortIsPaidAtTheQuotesMidpointWithoutAMarkPrice) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("s1", OrderSide::Sell, 100));

    // 0.1 at 65000.25 at 0.01%: 0.6500025, received.
    venue->process(funding(1, clock.now(), clock.now()));
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(1000065000250, 8));
}

TEST_F(SimulatedExchangeTest, TheLastForecastIsChargedWhenItsTimeComes) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));

    venue->process(funding(1, 2000ms, 1000ms, Price<>(650000, 1)));
    clock.advance_to(1500ms);
    venue->process(funding(2, 2000ms, 1500ms, Price<>(650000, 1)));
    EXPECT_EQ(venue->stats().funding_payments, 0u); // forecasts only, so far
    clock.advance_to(2000ms);
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(999870000000, 8)); // 0.02% of 6500.0 paid
    EXPECT_EQ(venue->stats().funding_payments, 1u);

    // The settled rate of that time, once it comes, was charged at it already.
    venue->process(funding(2, 2000ms, 2000ms, Price<>(650000, 1)));
    EXPECT_EQ(venue->stats().funding_payments, 1u);
}

TEST_F(SimulatedExchangeTest, NoPositionPaysNoFunding) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money<>(10000, 0)}}});
    venue->process(quote(650000, 650005));
    venue->process(funding(1, clock.now(), clock.now()));
    EXPECT_EQ(venue->account().balance("USDT"), Money<>(1000000000000, 8));
    EXPECT_TRUE(venue->account().funding().empty());
    EXPECT_EQ(venue->stats().funding_payments, 0u);
    EXPECT_EQ(venue->stats().funding_unpriced, 0u);
}
