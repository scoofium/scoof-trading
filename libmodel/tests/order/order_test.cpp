// Tests for orders, and the events that move them through their life.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "model/domain/Identifier.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/LiquiditySide.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"

namespace {
    using scoof::ClientOrderId;
    using scoof::Order;
    using scoof::OrderError;
    using scoof::OrderParams;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::TimeInForce;
    using scoof::TradeId;
    using scoof::VenueOrderId;
    using namespace std::chrono_literals;

    constexpr auto BTCUSDT = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");
    constexpr auto ETHUSDT = *scoof::InstrumentId::from("ETHUSDT-LINEAR.BYBIT");
    // Prices at 0.01, sizes at 0.001.
    const auto SPEC = *scoof::InstrumentSpec::from(BTCUSDT, Price<>(1, 2), Quantity<>(1, 3), Quantity<>(1, 3));
    const auto USDT = *scoof::Currency::from(2, "USDT");

    constexpr Price<> px(const std::int64_t raw) {
        return Price<>(raw, 2);
    }

    constexpr Quantity<> qty(const std::uint64_t raw) {
        return Quantity<>(raw, 3);
    }

    ClientOrderId cid(const std::string_view value = "my-order-1") {
        return *ClientOrderId::from(value);
    }

    VenueOrderId vid(const std::string_view value = "venue-1") {
        return *VenueOrderId::from(value);
    }

    // A buy limit order for 3.000 at 100.00.
    Order limit() {
        return *Order::from(SPEC, {.client_order_id = cid(), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = qty(3000), .price = px(10000)}, 1ms);
    }

    // `order` sent and working.
    Order& working(Order& order) {
        EXPECT_TRUE(order.apply(scoof::OrderSubmitted{.client_order_id = order.client_order_id(), .ts_venue = 2ms}));
        EXPECT_TRUE(order.apply(scoof::OrderAccepted{.client_order_id = order.client_order_id(), .venue_order_id = vid(), .ts_venue = 3ms}));
        return order;
    }

    scoof::OrderFilled fill(const std::string_view trade, const std::uint64_t quantity, const std::int64_t price, const std::chrono::milliseconds ts = 10ms) {
        return {.client_order_id = cid(), .venue_order_id = vid(), .instrument_id = BTCUSDT, .trade_id = *TradeId::from(trade), .side = OrderSide::Buy,
                .last_quantity = qty(quantity), .last_price = px(price), .liquidity_side = scoof::LiquiditySide::Maker,
                .commission = scoof::Money<>(1, 2), .commission_currency = USDT, .ts_venue = ts};
    }
}

static_assert(scoof::is_open(OrderStatus::PartiallyFilled));
static_assert(!scoof::is_open(OrderStatus::Initialized));
static_assert(scoof::is_closed(OrderStatus::Rejected));
static_assert(scoof::opposite(OrderSide::Buy) == OrderSide::Sell);

TEST(Identifier, HoldsShortNonEmptyValues) {
    EXPECT_EQ(cid("abc").value(), "abc");
    EXPECT_FALSE(ClientOrderId::from(""));
    EXPECT_FALSE(ClientOrderId::from(std::string(37, 'x')));
    EXPECT_TRUE(ClientOrderId::from(std::string(36, 'x')));
    EXPECT_EQ(cid("a"), cid("a"));
    EXPECT_LT(cid("a"), cid("b"));
    EXPECT_EQ(std::hash<ClientOrderId>{}(cid("a")), std::hash<ClientOrderId>{}(cid("a")));
}

TEST(Order, IsMadeOnlyAsTheInstrumentAllows) {
    const auto make = [](const OrderParams& params) { return Order::from(SPEC, params, 0ms); };
    const OrderParams market{.client_order_id = cid(), .quantity = qty(1)};
    EXPECT_TRUE(make(market));

    auto bad = market;
    bad.quantity = qty(0);
    EXPECT_FALSE(make(bad)) << "nothing to trade";
    bad.quantity = Quantity<>(1, 4);
    EXPECT_FALSE(make(bad)) << "a size finer than the instrument's";

    bad = market;
    bad.price = px(100);
    EXPECT_FALSE(make(bad)) << "a market order has no price";
    bad = market;
    bad.type = OrderType::Limit;
    EXPECT_FALSE(make(bad)) << "a limit order needs one";
    bad.price = Price<>(100, 3);
    EXPECT_FALSE(make(bad)) << "at the instrument's precision";
    bad.price = px(100);
    EXPECT_TRUE(make(bad));

    bad = market;
    bad.type = OrderType::StopMarket;
    EXPECT_FALSE(make(bad)) << "a stop order needs a trigger";
    bad.trigger_price = px(100);
    EXPECT_TRUE(make(bad));
    bad.type = OrderType::StopLimit;
    EXPECT_FALSE(make(bad)) << "a stop-limit needs both";
    bad.price = px(101);
    EXPECT_TRUE(make(bad));

    bad = market;
    bad.post_only = true;
    EXPECT_FALSE(make(bad)) << "post-only is for limit orders";
    bad.type = OrderType::Limit;
    bad.price = px(100);
    EXPECT_TRUE(make(bad));
    bad.time_in_force = TimeInForce::ImmediateOrCancel;
    EXPECT_FALSE(make(bad)) << "a post-only order must rest";
}

TEST(Order, KeepsItsTerms) {
    const auto order = limit();
    EXPECT_EQ(order.client_order_id(), cid());
    EXPECT_FALSE(order.venue_order_id());
    EXPECT_EQ(order.instrument_id(), BTCUSDT);
    EXPECT_EQ(order.side(), OrderSide::Buy);
    EXPECT_EQ(order.type(), OrderType::Limit);
    EXPECT_EQ(order.quantity(), qty(3000));
    EXPECT_EQ(order.price(), px(10000));
    EXPECT_FALSE(order.trigger_price());
    EXPECT_EQ(order.time_in_force(), TimeInForce::GoodTillCancel);
    EXPECT_EQ(order.status(), OrderStatus::Initialized);
    EXPECT_FALSE(order.is_open());
    EXPECT_EQ(order.filled_quantity(), qty(0));
    EXPECT_EQ(order.leaves_quantity(), qty(3000));
    EXPECT_FALSE(order.average_fill_price());
    EXPECT_EQ(order.ts_local(), 1ms);
    EXPECT_EQ(order.ts_last_venue(), std::nullopt);
    EXPECT_EQ(order.ts_last_local(), scoof::LocalTime(1ms));
}

TEST(Order, KeepsTheLastEventsTimesByEachClock) {
    auto order = limit();
    ASSERT_TRUE(order.apply(scoof::OrderSubmitted{.client_order_id = order.client_order_id(), .ts_local = 2ms}));
    EXPECT_EQ(order.ts_last_venue(), std::nullopt); // the engine's, which the venue has not heard of
    EXPECT_EQ(order.ts_last_local(), scoof::LocalTime(2ms));
    ASSERT_TRUE(order.apply(scoof::OrderAccepted{.client_order_id = order.client_order_id(), .venue_order_id = vid(), .ts_venue = 3ms, .ts_local = 9ms}));
    EXPECT_EQ(order.ts_last_venue(), scoof::VenueTime(3ms));
    EXPECT_EQ(order.ts_last_local(), scoof::LocalTime(9ms));

    auto refused = limit();
    ASSERT_TRUE(refused.apply(scoof::OrderRejected{.client_order_id = refused.client_order_id(), .reason = "no", .ts_local = 5ms}));
    EXPECT_EQ(refused.ts_last_venue(), std::nullopt);
    EXPECT_EQ(refused.ts_last_local(), scoof::LocalTime(5ms));
}

TEST(Order, FillsUntilFilled) {
    auto order = limit();
    working(order);
    EXPECT_EQ(order.status(), OrderStatus::Accepted);
    EXPECT_EQ(order.venue_order_id(), vid());
    EXPECT_TRUE(order.is_open());

    ASSERT_TRUE(order.apply(fill("t1", 1000, 10000, 10ms)));
    EXPECT_EQ(order.status(), OrderStatus::PartiallyFilled);
    EXPECT_EQ(order.filled_quantity(), qty(1000));
    EXPECT_EQ(order.leaves_quantity(), qty(2000));

    ASSERT_TRUE(order.apply(fill("t2", 2000, 10001, 11ms)));
    EXPECT_EQ(order.status(), OrderStatus::Filled);
    EXPECT_TRUE(order.is_closed());
    EXPECT_EQ(order.leaves_quantity(), qty(0));
    // 1 at 100.00 and 2 at 100.01: 300.02 in all, 100.00666... on average.
    EXPECT_EQ(order.fill_notional(), scoof::Money<>(30002000, 5));
    EXPECT_EQ(order.average_fill_price(), px(10001));
    EXPECT_EQ(order.average_fill_price(4), Price<>(1000067, 4));
    EXPECT_EQ(order.average_fill_price(1), Price<>(1000, 1));
    EXPECT_EQ(order.trade_ids().size(), 2u);
    EXPECT_EQ(order.ts_last_venue(), scoof::VenueTime(11ms));
    EXPECT_EQ(order.event_count(), 4u);
}

TEST(Order, BadFillsAreRefused) {
    auto order = limit();
    working(order);
    auto other = fill("t1", 1000, 10000);
    other.instrument_id = ETHUSDT;
    EXPECT_EQ(order.apply(other), std::unexpected(OrderError::WrongOrder));
    other = fill("t1", 1000, 10000);
    other.side = OrderSide::Sell;
    EXPECT_EQ(order.apply(other), std::unexpected(OrderError::WrongOrder));
    other = fill("t1", 1000, 10000);
    other.venue_order_id = vid("venue-2");
    EXPECT_EQ(order.apply(other), std::unexpected(OrderError::WrongOrder));
    other = fill("t1", 1000, 10000);
    other.client_order_id = cid("someone-else");
    EXPECT_EQ(order.apply(other), std::unexpected(OrderError::WrongOrder));

    EXPECT_EQ(order.apply(fill("t1", 0, 10000)), std::unexpected(OrderError::InvalidFill));
    other = fill("t1", 1000, 10000);
    other.last_price = Price<>(100000, 3);
    EXPECT_EQ(order.apply(other), std::unexpected(OrderError::InvalidFill));
    EXPECT_EQ(order.apply(fill("t1", 3001, 10000)), std::unexpected(OrderError::Overfill));

    ASSERT_TRUE(order.apply(fill("t1", 1000, 10000)));
    EXPECT_EQ(order.apply(fill("t1", 1000, 10000)), std::unexpected(OrderError::DuplicateFill));
    EXPECT_EQ(order.apply(fill("t2", 2001, 10000)), std::unexpected(OrderError::Overfill));
    EXPECT_EQ(order.filled_quantity(), qty(1000)); // as it was
    EXPECT_EQ(order.event_count(), 3u);
}

TEST(Order, AFillSentAgainAfterTheOrderClosedIsADuplicate) {
    // As a venue's sync after a reconnect may send the fills of an order already closed: what
    // says the fill was applied lets its owner leave the position as it is.
    auto filled = limit();
    working(filled);
    ASSERT_TRUE(filled.apply(fill("t1", 3000, 10000)));
    ASSERT_EQ(filled.status(), OrderStatus::Filled);
    EXPECT_EQ(filled.apply(fill("t1", 3000, 10000)), std::unexpected(OrderError::DuplicateFill));
    EXPECT_EQ(filled.apply(fill("t2", 1, 10000)), std::unexpected(OrderError::InvalidTransition)) << "a new fill of a closed order";

    auto canceled = limit();
    working(canceled);
    ASSERT_TRUE(canceled.apply(fill("t1", 1000, 10000)));
    ASSERT_TRUE(canceled.apply(scoof::OrderCanceled{.client_order_id = cid()}));
    EXPECT_EQ(canceled.apply(fill("t1", 1000, 10000)), std::unexpected(OrderError::DuplicateFill));
    EXPECT_EQ(canceled.filled_quantity(), qty(1000));
    EXPECT_EQ(canceled.event_count(), 4u);
}

TEST(Order, EventsMustFitItsStatus) {
    auto order = limit();
    const auto accepted = scoof::OrderAccepted{.client_order_id = cid(), .venue_order_id = vid()};
    EXPECT_EQ(order.apply(accepted), std::unexpected(OrderError::InvalidTransition)) << "not sent yet";
    EXPECT_EQ(order.apply(fill("t1", 1, 10000)), std::unexpected(OrderError::InvalidTransition));
    EXPECT_EQ(order.apply(scoof::OrderCanceled{.client_order_id = cid()}), std::unexpected(OrderError::InvalidTransition));
    ASSERT_TRUE(order.apply(scoof::OrderSubmitted{.client_order_id = cid()}));
    EXPECT_EQ(order.apply(scoof::OrderSubmitted{.client_order_id = cid()}), std::unexpected(OrderError::InvalidTransition));
    EXPECT_EQ(order.apply(scoof::OrderTriggered{.client_order_id = cid()}), std::unexpected(OrderError::InvalidTransition));
    ASSERT_TRUE(order.apply(accepted));
    EXPECT_EQ(order.apply(scoof::OrderTriggered{.client_order_id = cid()}), std::unexpected(OrderError::InvalidTransition)) << "not a stop order";
    EXPECT_EQ(order.apply(scoof::OrderRejected{.client_order_id = cid(), .reason = "late"}), std::unexpected(OrderError::InvalidTransition));
    EXPECT_EQ(order.apply(scoof::OrderCanceled{.client_order_id = cid("someone-else")}), std::unexpected(OrderError::WrongOrder));

    ASSERT_TRUE(order.apply(scoof::OrderCanceled{.client_order_id = cid(), .ts_venue = 9ms}));
    EXPECT_EQ(order.status(), OrderStatus::Canceled);
    EXPECT_EQ(order.leaves_quantity(), qty(0));
    EXPECT_EQ(order.apply(fill("t1", 1, 10000)), std::unexpected(OrderError::InvalidTransition));
    EXPECT_EQ(order.apply(scoof::OrderExpired{.client_order_id = cid()}), std::unexpected(OrderError::InvalidTransition));
}

TEST(Order, AStopOrderIsTriggered) {
    auto order = *Order::from(SPEC, {.client_order_id = cid(), .side = OrderSide::Sell, .type = OrderType::StopMarket, .quantity = qty(1), .trigger_price = px(9000)}, 0ms);
    working(order);
    ASSERT_TRUE(order.apply(scoof::OrderTriggered{.client_order_id = cid()}));
    EXPECT_EQ(order.status(), OrderStatus::Triggered);
    EXPECT_TRUE(order.is_open());
    ASSERT_TRUE(order.apply(scoof::OrderExpired{.client_order_id = cid()}));
    EXPECT_EQ(order.status(), OrderStatus::Expired);
}

TEST(Order, ARejectionKeepsItsReason) {
    auto order = limit();
    ASSERT_TRUE(order.apply(scoof::OrderSubmitted{.client_order_id = cid()}));
    ASSERT_TRUE(order.apply(scoof::OrderRejected{.client_order_id = cid(), .reason = "insufficient balance"}));
    EXPECT_EQ(order.status(), OrderStatus::Rejected);
    EXPECT_EQ(order.reject_reason(), "insufficient balance");
    // Refused before it was sent, too.
    auto unsent = limit();
    EXPECT_TRUE(unsent.apply(scoof::OrderRejected{.client_order_id = cid(), .reason = "risk"}));
}

TEST(Order, UpdatesChangeTheTerms) {
    auto order = limit();
    working(order);
    ASSERT_TRUE(order.apply(fill("t1", 1000, 10000)));
    ASSERT_TRUE(order.apply(scoof::OrderUpdated{.client_order_id = cid(), .quantity = qty(2000), .price = px(9990)}));
    EXPECT_EQ(order.quantity(), qty(2000));
    EXPECT_EQ(order.price(), px(9990));
    EXPECT_EQ(order.leaves_quantity(), qty(1000));
    EXPECT_EQ(order.status(), OrderStatus::PartiallyFilled);

    EXPECT_EQ(order.apply(scoof::OrderUpdated{.client_order_id = cid(), .quantity = qty(1000)}), std::unexpected(OrderError::InvalidUpdate)) << "no more than filled";
    EXPECT_EQ(order.apply(scoof::OrderUpdated{.client_order_id = cid(), .quantity = Quantity<>(30, 2)}), std::unexpected(OrderError::InvalidUpdate));
    EXPECT_EQ(order.apply(scoof::OrderUpdated{.client_order_id = cid(), .quantity = qty(2500), .trigger_price = px(1)}), std::unexpected(OrderError::InvalidUpdate))
        << "a limit order has no trigger";
    EXPECT_EQ(order.apply(scoof::OrderUpdated{.client_order_id = cid(), .quantity = qty(2500), .price = Price<>(1, 1)}), std::unexpected(OrderError::InvalidUpdate));
    EXPECT_EQ(order.quantity(), qty(2000)); // as it was
}

TEST(Order, ALateAcknowledgementOnlyRecordsTheVenuesId) {
    // The fill came first, on another stream.
    auto order = limit();
    ASSERT_TRUE(order.apply(scoof::OrderSubmitted{.client_order_id = cid()}));
    ASSERT_TRUE(order.apply(fill("t1", 1000, 10000)));
    ASSERT_TRUE(order.apply(scoof::OrderAccepted{.client_order_id = cid(), .venue_order_id = vid()}));
    EXPECT_EQ(order.status(), OrderStatus::PartiallyFilled);
    EXPECT_EQ(order.venue_order_id(), vid());
    EXPECT_EQ(order.apply(scoof::OrderAccepted{.client_order_id = cid(), .venue_order_id = vid("venue-2")}), std::unexpected(OrderError::WrongOrder));
}

TEST(OrderEvent, NamesItsOrder) {
    const scoof::OrderEvent submitted = scoof::OrderSubmitted{.client_order_id = cid()};
    EXPECT_EQ(scoof::client_order_id_of(submitted), cid());
    const scoof::OrderEvent canceled = scoof::OrderCanceled{.client_order_id = *ClientOrderId::from("other")};
    EXPECT_EQ(scoof::client_order_id_of(canceled), *ClientOrderId::from("other"));
}

TEST(Order, AppliesAnyEvent) {
    auto order = limit();
    const scoof::OrderEvent submitted = scoof::OrderSubmitted{.client_order_id = cid()};
    ASSERT_TRUE(order.apply(submitted));
    EXPECT_EQ(order.status(), OrderStatus::Submitted);
}

// Names are constant expressions, so they can be checked where the enums are.
static_assert(to_string(OrderSide::Buy) == "buy");

TEST(OrderNames, NameEachValue) {
    EXPECT_EQ(to_string(OrderSide::Sell), "sell");
    EXPECT_EQ(to_string(OrderType::StopLimit), "stop limit");
    EXPECT_EQ(to_string(OrderStatus::PartiallyFilled), "partially filled");
    EXPECT_EQ(to_string(TimeInForce::ImmediateOrCancel), "IOC");
    EXPECT_EQ(to_string(scoof::LiquiditySide::Taker), "taker");
    EXPECT_EQ(to_string(OrderError::DuplicateFill), "duplicate fill");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(OrderStatus::Rejected); ++i) {
        EXPECT_NE(to_string(static_cast<OrderStatus>(i)), "?") << int{i};
    }
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(OrderError::Overflow); ++i) {
        EXPECT_NE(to_string(static_cast<OrderError>(i)), "?") << int{i};
    }
    // A value no enumerator has, as a number read from outside could be, still has a name.
    EXPECT_EQ(to_string(static_cast<OrderStatus>(200)), "?");
}

TEST(OrderNames, FormatAsTheirNames) {
    EXPECT_EQ(std::format("{} {} {:>4} {}", OrderSide::Buy, OrderType::Market, TimeInForce::FillOrKill, OrderStatus::Canceled), "buy market  FOK canceled");
    EXPECT_EQ(std::format("{:<6}|", scoof::LiquiditySide::Maker), "maker |");
}
