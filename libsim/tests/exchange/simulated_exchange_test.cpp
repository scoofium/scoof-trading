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
#include "model/instrument/CurrencyPair.h"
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
                                                   .quantity = Quantity(quantity, 3),
                                                   .price = price ? std::optional(Price(*price, 1)) : std::nullopt,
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

TEST_F(SimulatedExchangeTest, AFeeIsRoundedOnceToItsCurrency) {
    // A contract of prices at 0.01 and sizes at 0.00000001, settled in cents. 4999.99999960
    // at 1.00 is a notional of 10 digits, and a millionth of it 0.0049999999996: no cent. Rounded
    // at the notional's digits first, it was 0.0050000000, and then a cent.
    const auto cents = *scoof::Currency::from(2, "USD");
    const auto id = *scoof::InstrumentId::from("XUSD-LINEAR.BYBIT");
    const auto spec = *scoof::InstrumentSpec::from(id, Price(1, 2), Quantity(1, 8), Quantity(1, 8));
    instruments.add(scoof::Instrument(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "X"), cents, cents)));
    venue_with({.fees = {.maker_ppm = 0, .taker_ppm = 1}, .deposits = {{.currency = cents, .amount = Money(100000, 0)}}});
    venue->process(scoof::QuoteTick::from(id, Price(99, 2), Price(100, 2), Quantity(1'000'000'000'000, 8), Quantity(1'000'000'000'000, 8), 0ms, 0ms).value());
    submit(*Order::from(spec,
                        scoof::OrderParams{.client_order_id = *ClientOrderId::from("b1"),
                                           .side = OrderSide::Buy,
                                           .type = OrderType::Market,
                                           .quantity = Quantity(499'999'999'960, 8),
                                           .time_in_force = TimeInForce::ImmediateOrCancel},
                        clock.now()));
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_TRUE(scoof::identical(fills[0].commission, Money(0, 2))) << std::format("{}", fills[0].commission);
}

TEST_F(SimulatedExchangeTest, FillsReachTheEngineChargedTheirFeesAndMoveTheAccount) {
    venue_with({.fees = {.maker_ppm = 200, .taker_ppm = 500}, .deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005)); // 65000.0 / 65000.5
    submit(make("b1", OrderSide::Buy, 100));
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 filled 100@650005"}));
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_EQ(fills[0].commission, Money(325002500, 8)); // 6500.05 at 0.05%: 3.250025
    EXPECT_EQ(fills[0].commission_currency.symbol(), "USDT");
    EXPECT_EQ(fills[0].liquidity_side, scoof::LiquiditySide::Taker);
    EXPECT_EQ(venue->account().balance("USDT"), Money(999674997500, 8));

    submit(make("s1", OrderSide::Sell, 100, 651000));
    venue->process(trade(651001));
    EXPECT_EQ(heard.back(), "s1 filled 100@651000");
    EXPECT_EQ(fills.back().liquidity_side, scoof::LiquiditySide::Maker);
    // 9.95 made on 0.1 from 65000.5 to 65100.0, and 6510.0 at 0.02%, 1.302, paid
    EXPECT_EQ(venue->account().balance("USDT"), Money(1000539797500, 8));
    EXPECT_FALSE(execution.position(scoof::sim::test::btc())->is_open());
    EXPECT_EQ(venue->stats().fills, 2u);
}

TEST_F(SimulatedExchangeTest, AFillTheAccountCannotHoldIsNoFillAndCancelsItsOrder) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005));
    // Nine thousand billion coins at 65000.5: more than a position's worth can be counted in.
    submit(make("b1", OrderSide::Buy, 9'000'000'000'000'000'000ULL));
    EXPECT_EQ(heard, (Heard{"b1 submitted", "b1 accepted", "b1 canceled"}));
    EXPECT_TRUE(fills.empty());
    EXPECT_EQ(venue->stats().fills, 0u);
    EXPECT_EQ(venue->stats().fills_refused, 1u);
    EXPECT_EQ(venue->account().position(scoof::sim::test::btc()), nullptr);
    EXPECT_EQ(venue->account().balance("USDT"), Money(1000000000000, 8)); // the deposit, untouched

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
    EXPECT_EQ(fills.at(0).ts_venue, 1050ms);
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
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .quantity = Quantity(2, 0)}));
    EXPECT_EQ(heard.back(), "b1 updated 2000");
    EXPECT_EQ(order("b1").quantity(), Quantity(2000, 3));
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .price = Price(650010, 1)})); // into the market
    EXPECT_EQ(heard.back(), "b1 filled 2000@650005");
    EXPECT_EQ(order("b1").price(), Price(650010, 1));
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
    venue->process(scoof::QuoteTick::from(okx, scoof::Price(1, 1), scoof::Price(2, 1), scoof::Quantity(1, 3), scoof::Quantity(1, 3), 0ms, 0ms).value());
    EXPECT_EQ(venue->matcher(okx), nullptr);
}

namespace {
    // A funding rate of BTC_PERPETUAL of `rate` ten-thousandths, for `funding_time`, given at `at`.
    scoof::FundingRate funding(const std::int64_t rate, const std::chrono::milliseconds funding_time, const std::chrono::milliseconds at,
                               const std::optional<Price> mark = std::nullopt) {
        return scoof::FundingRate(scoof::sim::test::btc(), scoof::Rate(rate, 4), funding_time, mark, at, at);
    }
}

TEST_F(SimulatedExchangeTest, ASettledRateChargesTheOpenPositionOnceAtTheMarkPrice) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));

    // A long of 0.1 at a mark of 65000.0 pays 0.01%: 0.65.
    venue->process(funding(1, clock.now().since_epoch(), clock.now().since_epoch(), Price(650000, 1)));
    EXPECT_EQ(venue->account().balance("USDT"), Money(999935000000, 8));
    EXPECT_EQ(venue->account().funding().at("USDT"), Money(-65000000, 8));
    EXPECT_EQ(venue->account().position(scoof::sim::test::btc())->funding(), Money(-65000000, 8));
    EXPECT_EQ(venue->stats().funding_payments, 1u);

    // The same funding time again, as a recording may repeat it, is charged already.
    venue->process(funding(1, clock.now().since_epoch(), clock.now().since_epoch(), Price(650000, 1)));
    EXPECT_EQ(venue->account().balance("USDT"), Money(999935000000, 8));
    EXPECT_EQ(venue->stats().funding_payments, 1u);
}

TEST_F(SimulatedExchangeTest, AShortIsPaidAtTheQuotesMidpointWithoutAMarkPrice) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("s1", OrderSide::Sell, 100));

    // 0.1 at 65000.25 at 0.01%: 0.6500025, received.
    venue->process(funding(1, clock.now().since_epoch(), clock.now().since_epoch()));
    EXPECT_EQ(venue->account().balance("USDT"), Money(1000065000250, 8));
}

TEST_F(SimulatedExchangeTest, TheLastForecastIsChargedWhenItsTimeComes) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));

    venue->process(funding(1, 2000ms, 1000ms, Price(650000, 1)));
    clock.advance_to(1500ms);
    venue->process(funding(2, 2000ms, 1500ms, Price(650000, 1)));
    EXPECT_EQ(venue->stats().funding_payments, 0u); // forecasts only, so far
    clock.advance_to(2000ms);
    EXPECT_EQ(venue->account().balance("USDT"), Money(999870000000, 8)); // 0.02% of 6500.0 paid
    EXPECT_EQ(venue->stats().funding_payments, 1u);

    // The settled rate of that time, once it comes, was charged at it already.
    venue->process(funding(2, 2000ms, 2000ms, Price(650000, 1)));
    EXPECT_EQ(venue->stats().funding_payments, 1u);
}

TEST_F(SimulatedExchangeTest, NoPositionPaysNoFunding) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(10000, 0)}}});
    venue->process(quote(650000, 650005));
    venue->process(funding(1, clock.now().since_epoch(), clock.now().since_epoch()));
    EXPECT_EQ(venue->account().balance("USDT"), Money(1000000000000, 8));
    EXPECT_TRUE(venue->account().funding().empty());
    EXPECT_EQ(venue->stats().funding_payments, 0u);
    EXPECT_EQ(venue->stats().funding_unpriced, 0u);
}

namespace {
    const scoof::InstrumentId BTC_SPOT = scoof::sim::test::btc_spot();
    const scoof::Currency& BTC = scoof::sim::test::btc_coin();

    class SpotExchangeTest: public SimulatedExchangeTest {
    protected:
        void SetUp() override {
            instruments.add(scoof::sim::test::spot_pair());
        }

        // An order of BTC_SPOT of `quantity` millionths; at `price` tenths for a limit.
        Order spot(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::optional<std::int64_t> price = std::nullopt) const {
            return *Order::from(scoof::spec_of(*instruments.find(BTC_SPOT)),
                                scoof::OrderParams{.client_order_id = *ClientOrderId::from(id),
                                                   .side = side,
                                                   .type = price ? OrderType::Limit : OrderType::Market,
                                                   .quantity = Quantity(quantity, 6),
                                                   .price = price ? std::optional(Price(*price, 1)) : std::nullopt,
                                                   .time_in_force = price ? TimeInForce::GoodTillCancel : TimeInForce::ImmediateOrCancel},
                                clock.now());
        }

        // A stop-limit order of BTC_SPOT of `quantity` millionths, at `price` tenths once the market reaches `trigger` tenths.
        Order spot_stop(const std::string_view id, const OrderSide side, const std::uint64_t quantity, const std::int64_t price, const std::int64_t trigger) const {
            return *Order::from(scoof::spec_of(*instruments.find(BTC_SPOT)),
                                scoof::OrderParams{.client_order_id = *ClientOrderId::from(id),
                                                   .side = side,
                                                   .type = OrderType::StopLimit,
                                                   .quantity = Quantity(quantity, 6),
                                                   .price = Price(price, 1),
                                                   .trigger_price = Price(trigger, 1)},
                                clock.now());
        }

        static scoof::QuoteTick spot_quote(const std::int64_t bid, const std::int64_t ask) {
            return scoof::QuoteTick::from(BTC_SPOT, scoof::Price(bid, 1), scoof::Price(ask, 1), scoof::Quantity(1000000, 6), scoof::Quantity(1000000, 6), 0ms, 0ms).value();
        }

        static scoof::TradeTick spot_trade(const std::int64_t price) {
            return *scoof::TradeTick::from(BTC_SPOT, Price(price, 1), Quantity(1000000, 6), scoof::AggressorSide::Buyer, std::format("s{}", price), 0ms, 0ms);
        }

        static SimulatedExchangeConfig dollars(const std::int64_t amount, const scoof::sim::Fees fees = {}) {
            return {.fees = fees, .deposits = {{.currency = usdt(), .amount = Money(amount, 0)}}};
        }
    };
}

TEST_F(SpotExchangeTest, ABuyPaysCashAndItsFeeInTheBaseCurrencyItReceives) {
    venue_with(dollars(10000, {.maker_ppm = 0, .taker_ppm = 1000}));
    venue->process(spot_quote(650000, 650005));
    submit(spot("b1", OrderSide::Buy, 100000)); // 0.1 at 65000.5: 6500.05
    ASSERT_EQ(fills.size(), 1u);
    EXPECT_EQ(fills[0].commission_currency, BTC);
    EXPECT_EQ(fills[0].commission, Money(10000, 8)); // 0.1% of 0.1 BTC
    EXPECT_EQ(venue->account().balance("USDT"), Money(349995000000, 8));
    EXPECT_EQ(venue->account().balance("BTC"), Money(9990000, 8));
    EXPECT_EQ(execution.position(BTC_SPOT)->quantity(), Quantity(99900, 6));

    // Worth the holding at the bid in dollars, and no more besides in bitcoin.
    EXPECT_EQ(venue->equity("USDT"), Money(349995000000 + 649350000000, 8)); // 3499.95 and 0.0999 at 65000.0
    EXPECT_EQ(venue->equity("BTC"), Money(0, 8));
    // Buying is no fall of what the account had; the fee, 0.0001 BTC at its cost, is.
    EXPECT_EQ(venue->account().max_drawdown("USDT"), Money(650005000, 8));

    // A sell's fee is in the dollars it receives.
    submit(spot("s1", OrderSide::Sell, 99900));
    ASSERT_EQ(fills.size(), 2u);
    EXPECT_EQ(fills[1].commission_currency, usdt());
    EXPECT_EQ(fills[1].commission, Money(649350000, 8)); // 0.1% of 6493.50
    EXPECT_EQ(venue->account().balance("BTC"), Money(0, 8));
    EXPECT_EQ(venue->account().balance("USDT"), Money(349995000000 + 649350000000 - 649350000, 8));
    EXPECT_FALSE(execution.position(BTC_SPOT)->is_open());
}

TEST_F(SpotExchangeTest, AnOrderTheBalanceCannotPayForIsRefused) {
    venue_with(dollars(1000));
    venue->process(spot_quote(650000, 650005));
    submit(spot("s1", OrderSide::Sell, 1, 660000));    // none held
    submit(spot("b1", OrderSide::Buy, 20000, 650000)); // 1300
    submit(spot("b2", OrderSide::Buy, 10000, 640000)); // 640, resting
    submit(spot("b3", OrderSide::Buy, 6000, 640000));  // 384, of 360 not locked
    submit(spot("b4", OrderSide::Buy, 5000));          // 325.0025 at the ask
    EXPECT_EQ(heard, (Heard{"s1 submitted", "s1 rejected: insufficient balance", "b1 submitted", "b1 rejected: insufficient balance", "b2 submitted",
                            "b2 accepted", "b3 submitted", "b3 rejected: insufficient balance", "b4 submitted", "b4 accepted", "b4 filled 5000@650005"}));
    // A sell of no more than is held, less what the open sells have locked.
    submit(spot("s2", OrderSide::Sell, 3000, 660000));
    submit(spot("s3", OrderSide::Sell, 2001, 660000));
    EXPECT_EQ(heard.back(), "s3 rejected: insufficient balance");
    EXPECT_EQ(order("s2").status(), OrderStatus::Accepted);
}

TEST_F(SpotExchangeTest, ItsBalancesReachTheEngineWithWhatIsLocked) {
    venue_with(dollars(1000));
    ASSERT_NE(execution.balance("BYBIT", "USDT"), nullptr) << "told when started";
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->total(), Money(100000000000, 8));

    submit(spot("b1", OrderSide::Buy, 10000, 640000)); // 640, resting
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(64000000000, 8));
    ASSERT_TRUE(execution.cancel(*ClientOrderId::from("b1")));
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(0, 8));
    EXPECT_EQ(venue->stats().balances_untaken, 0u);
}

TEST_F(SimulatedExchangeTest, AVenueOfContractsAloneReportsNoBalances) {
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(1000, 0)}}});
    venue->process(quote(650000, 650005));
    submit(make("b1", OrderSide::Buy, 100));
    EXPECT_EQ(execution.balance("BYBIT", "USDT"), nullptr);
}

TEST_F(SpotExchangeTest, AStopLimitBuyLocksAtItsPriceWhateverItsTriggerIsMovedTo) {
    venue_with(dollars(1000));
    venue->process(spot_quote(650000, 650005));
    submit(spot_stop("b1", OrderSide::Buy, 10000, 670000, 660000)); // 0.01 at 67000.0, once at 66000.0
    ASSERT_EQ(order("b1").status(), OrderStatus::Accepted);
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(67000000000, 8)); // 670

    // A new trigger alone leaves the price it would buy at, and so what it locks.
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .trigger_price = Price(665000, 1)}));
    ASSERT_EQ(order("b1").trigger_price(), Price(665000, 1));
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(67000000000, 8));

    // A new price is what it locks at.
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .price = Price(680000, 1)}));
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(68000000000, 8));
}

TEST_F(SimulatedExchangeTest, ADepositItsCurrencyCannotHoldIsCounted) {
    // 10^11 USDT is past what a balance of hundred-millionths can count.
    venue_with({.deposits = {{.currency = usdt(), .amount = Money(1000, 0)}, {.currency = usdt(), .amount = Money(100000000000, 0)}}});
    EXPECT_EQ(venue->account().balance("USDT"), Money(100000000000, 8));
    EXPECT_EQ(venue->stats().deposits_refused, 1u);

    // And again when it starts over.
    venue->reset();
    EXPECT_EQ(venue->account().balance("USDT"), Money(100000000000, 8));
    EXPECT_EQ(venue->stats().deposits_refused, 1u);
}

TEST_F(SpotExchangeTest, NewTermsTheBalanceCannotPayForAreRefused) {
    venue_with(dollars(1000));
    venue->process(spot_quote(650000, 650005));
    submit(spot("b1", OrderSide::Buy, 10000, 640000)); // 640, resting
    ASSERT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(64000000000, 8));

    // 1280 of the 1000 held: kept as it was.
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .quantity = Quantity(20000, 6)}));
    EXPECT_EQ(venue->stats().modifies_refused, 1u);
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(64000000000, 8));
    EXPECT_EQ(venue->matcher(BTC_SPOT)->find(*ClientOrderId::from("b1"))->leaves, Quantity(10000, 6));

    // 960, of the 1000 its own 640 is part of.
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .quantity = Quantity(15000, 6)}));
    EXPECT_EQ(venue->stats().modifies_refused, 1u);
    EXPECT_EQ(execution.balance("BYBIT", "USDT")->locked(), Money(96000000000, 8));

    // A higher price is paid for too: 15 at 67000.0 is 1005.
    ASSERT_TRUE(execution.modify({.client_order_id = *ClientOrderId::from("b1"), .price = Price(670000, 1)}));
    EXPECT_EQ(venue->stats().modifies_refused, 2u);
    EXPECT_EQ(venue->matcher(BTC_SPOT)->find(*ClientOrderId::from("b1"))->price(), Price(640000, 1));
}
