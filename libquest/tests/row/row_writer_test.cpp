// Tests for write_row(): the line each of the model's types makes, checked against the line
// built by hand of the columns it should have, so that what is tested is which columns, of
// which types, in which order; libconnect's tests check the bytes of each type.

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpDecimal.h"
#include "connect/ilp/IlpTimestamp.h"
#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/Order.h"
#include "model/order/event/OrderAccepted.h"
#include "model/order/event/OrderFilled.h"
#include "model/order/event/OrderSubmitted.h"
#include "model/position/MarkedPosition.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "quest/row/RowWriter.h"
#include "quest/table/QuestTables.h"

// A type of the test's own, of a count no LONG holds.
namespace scoof::test_types {
    struct Counted final {
        std::uint64_t count;
        LocalTime ts_local;
    };
}

template<>
struct scoof::Schema<scoof::test_types::Counted> {
    static constexpr std::string_view name = "counted";
    static constexpr std::tuple fields{
        Field{"count", [](const test_types::Counted& counted) { return counted.count; }},
        Field{"ts_local", [](const test_types::Counted& counted) { return counted.ts_local; }},
    };
};

template<>
struct scoof::quest::QuestTable<scoof::test_types::Counted> {
    static constexpr std::string_view table = "counted";
    static constexpr std::string_view designated = "ts_local";
    static constexpr auto dedup_keys = NO_NAMES;
    static constexpr auto symbols = NO_NAMES;
    static constexpr auto omitted = NO_NAMES;
};

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using ilp::IlpBuffer;
    using ilp::IlpDecimal;
    using ilp::IlpTimestamp;
    using ilp::IlpVersion;
    using quest::QuestErrc;
    using quest::write_row;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT"); // prices at 0.1, sizes at 0.001

    IlpTimestamp at(const std::chrono::milliseconds ms) {
        return IlpTimestamp{ms};
    }

    IlpDecimal dec(const std::int64_t raw, const std::uint8_t scale) {
        return IlpDecimal::of(raw, scale);
    }

    IlpDecimal udec(const std::uint64_t raw, const std::uint8_t scale) {
        return IlpDecimal::of(raw, scale);
    }

    template<typename T>
    std::string line_of(const T& item) {
        IlpBuffer buffer(IlpVersion::v3);
        const auto written = write_row(buffer, item);
        EXPECT_TRUE(written) << (written ? "" : written.error().detail);
        return std::string(buffer.data());
    }

    // A line built by `build` on a buffer begun with `table`.
    template<typename Build>
    std::string expected(const std::string_view table, Build build, const std::chrono::milliseconds time) {
        IlpBuffer buffer(IlpVersion::v3);
        build(buffer.table(table));
        EXPECT_TRUE(buffer.at(at(time)));
        return std::string(buffer.data());
    }
}

TEST(RowWriterTest, ATradeIsItsInstrumentAndAggressorAsSymbolsThenItsColumns) {
    const auto trade = *TradeTick::from(BTC, Price(670005, 1), Quantity(1200, 3), AggressorSide::Seller, "t-1", 5ms, 6ms);
    EXPECT_EQ(line_of(trade), expected("trades", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .symbol("aggressor", "seller")
            .decimal("price", dec(670005, 1))
            .decimal("size", udec(1200, 3))
            .string("trade_id", "t-1")
            .timestamp("ts_local", at(6ms));
    }, 5ms));
}

TEST(RowWriterTest, AQuoteIsItsPricesAndSizes) {
    const auto quote = *QuoteTick::from(BTC, Price(670000, 1), Price(670005, 1), Quantity(1500, 3), Quantity(20, 3), 5ms, 6ms);
    EXPECT_EQ(line_of(quote), expected("quotes", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .decimal("bid", dec(670000, 1))
            .decimal("ask", dec(670005, 1))
            .decimal("bid_size", udec(1500, 3))
            .decimal("ask_size", udec(20, 3))
            .timestamp("ts_local", at(6ms));
    }, 5ms));
}

TEST(RowWriterTest, ABarIsOfItsBarType) {
    const auto type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    const auto bar = *Bar::from(type, Price(670000, 1), Price(670500, 1), Price(669800, 1), Price(670100, 1), Quantity(12345, 3), 60'000ms, 60'010ms);
    EXPECT_EQ(line_of(bar), expected("bars", [](IlpBuffer& line) {
        line.symbol("bar_type", "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL")
            .decimal("open", dec(670000, 1))
            .decimal("high", dec(670500, 1))
            .decimal("low", dec(669800, 1))
            .decimal("close", dec(670100, 1))
            .decimal("volume", udec(12345, 3))
            .timestamp("ts_local", at(60'010ms));
    }, 60'000ms));
}

TEST(RowWriterTest, AFundingRateWithoutAMarkLeavesItOut) {
    const FundingRate with(BTC, Rate(-125, 6), 8h, Price(670012, 1), 1ms, 2ms);
    EXPECT_EQ(line_of(with), expected("funding", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .decimal("rate", dec(-125, 6))
            .timestamp("funding_time", at(8h))
            .decimal("mark_price", dec(670012, 1))
            .timestamp("ts_local", at(2ms));
    }, 1ms));

    const FundingRate without(BTC, Rate(1, 7), 16h, std::nullopt, 3ms, 4ms);
    EXPECT_EQ(line_of(without), expected("funding", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT").decimal("rate", dec(1, 7)).timestamp("funding_time", at(16h)).timestamp("ts_local", at(4ms));
    }, 3ms));
}

TEST(RowWriterTest, ALiquidationIsItsSideAsASymbol) {
    const auto liquidation = *Liquidation::from(BTC, PositionSide::Short, Price(671000, 1), Quantity(25, 3), 1ms, 2ms);
    EXPECT_EQ(line_of(liquidation), expected("liquidations", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .symbol("side", "short")
            .decimal("price", dec(671000, 1))
            .decimal("size", udec(25, 3))
            .timestamp("ts_local", at(2ms));
    }, 1ms));
}

TEST(RowWriterTest, AFillHasItsCommissionCurrencyAsASymbol) {
    const OrderFilled fill{.client_order_id = *ClientOrderId::from("o-1"),
                           .venue_order_id = *VenueOrderId::from("v-1"),
                           .instrument_id = BTC,
                           .trade_id = *TradeId::from("t-1"),
                           .side = OrderSide::Sell,
                           .last_quantity = Quantity(1200, 3),
                           .last_price = Price(670005, 1),
                           .liquidity_side = LiquiditySide::Maker,
                           .commission = Money(-25, 8),
                           .commission_currency = *Currency::from(8, "USDT"),
                           .ts_venue = 7ms,
                           .ts_local = 8ms};
    EXPECT_EQ(line_of(fill), expected("fills", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .symbol("side", "sell")
            .symbol("liquidity", "maker")
            .symbol("commission_currency", "USDT")
            .string("client_order_id", "o-1")
            .string("venue_order_id", "v-1")
            .string("trade_id", "t-1")
            .decimal("quantity", udec(1200, 3))
            .decimal("price", dec(670005, 1))
            .decimal("commission", dec(-25, 8))
            .timestamp("ts_local", at(8ms));
    }, 7ms));
}

TEST(RowWriterTest, ATableOfAnotherNameMayBeGiven) {
    const auto trade = *TradeTick::from(BTC, Price(670005, 1), Quantity(1200, 3), AggressorSide::Buyer, "t-1", 5ms, 6ms);
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(write_row(buffer, "paper_trades", trade));
    EXPECT_TRUE(buffer.data().starts_with("paper_trades,instrument="));
}

TEST(RowWriterTest, ARefusedLineSaysWhyAndLeavesTheLinesBefore) {
    const auto trade = *TradeTick::from(BTC, Price(670005, 1), Quantity(1200, 3), AggressorSide::Buyer, "t-1", 5ms, 6ms);
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(write_row(buffer, trade));
    const auto before = std::string(buffer.data());

    const auto refused = write_row(buffer, "bad/name", trade);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, QuestErrc::line_refused);
    EXPECT_EQ(refused.error().detail, "invalid table name: bad/name");
    EXPECT_EQ(buffer.data(), before);
    EXPECT_EQ(buffer.rows(), 1u);
}

TEST(RowWriterTest, DecimalsNeedABufferOfV3) {
    const auto trade = *TradeTick::from(BTC, Price(670005, 1), Quantity(1200, 3), AggressorSide::Buyer, "t-1", 5ms, 6ms);
    IlpBuffer buffer(IlpVersion::v2);
    const auto refused = write_row(buffer, trade);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().detail, "a column the protocol version cannot write: price");
}

namespace {
    OrderFilled fill_of(const ClientOrderId& id, const OrderSide side, const std::uint64_t quantity, const std::int64_t price, const std::chrono::milliseconds at) {
        return {.client_order_id = id,
                .venue_order_id = *VenueOrderId::from("v-1"),
                .instrument_id = BTC,
                .trade_id = *TradeId::from("t-1"),
                .side = side,
                .last_quantity = Quantity(quantity, 3),
                .last_price = Price(price, 1),
                .commission = Money(0, 8),
                .commission_currency = *Currency::from(8, "USDT"),
                .ts_venue = at,
                .ts_local = at + 1ms};
    }
}

TEST(RowWriterTest, AnOrderIsItsStateAtItsLastEvent) {
    const auto spec = *InstrumentSpec::from(BTC, Price(1, 1), Quantity(1, 3), Quantity(1, 3));
    auto order = *Order::from(spec, {.client_order_id = *ClientOrderId::from("o-1"), .side = OrderSide::Buy, .type = OrderType::Limit, .quantity = Quantity(2000, 3),
                                     .price = Price(670000, 1)},
                              1ms);
    ASSERT_TRUE(order.apply(OrderSubmitted{.client_order_id = order.client_order_id(), .ts_local = 2ms}));
    ASSERT_TRUE(order.apply(OrderAccepted{.client_order_id = order.client_order_id(), .venue_order_id = *VenueOrderId::from("v-1"), .ts_venue = 3ms, .ts_local = 4ms}));
    ASSERT_TRUE(order.apply(fill_of(order.client_order_id(), OrderSide::Buy, 500, 670000, 5ms)));

    EXPECT_EQ(line_of(order), expected("orders", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .symbol("side", "buy")
            .symbol("type", "limit")
            .symbol("time_in_force", "GTC")
            .symbol("status", "partially filled")
            .string("client_order_id", "o-1")
            .string("venue_order_id", "v-1")
            .decimal("quantity", udec(2000, 3))
            .decimal("price", dec(670000, 1))
            .boolean("post_only", false)
            .boolean("reduce_only", false)
            .decimal("filled_quantity", udec(500, 3))
            .decimal("average_fill_price", dec(670000, 1))
            .int64("events", 3)
            .timestamp("ts_created", at(1ms))
            .timestamp("ts_last_venue", at(5ms));
    }, 6ms));
}

TEST(RowWriterTest, AnOrderNotYetSentHasNothingOfTheVenue) {
    const auto spec = *InstrumentSpec::from(BTC, Price(1, 1), Quantity(1, 3), Quantity(1, 3));
    const auto order = *Order::from(spec, {.client_order_id = *ClientOrderId::from("o-1"), .quantity = Quantity(1000, 3)}, 1ms);
    EXPECT_EQ(line_of(order), expected("orders", [](IlpBuffer& line) {
        line.symbol("instrument", "BTCUSDT-LINEAR.BYBIT")
            .symbol("side", "buy")
            .symbol("type", "market")
            .symbol("time_in_force", "GTC")
            .symbol("status", "initialized")
            .string("client_order_id", "o-1")
            .decimal("quantity", udec(1000, 3))
            .boolean("post_only", false)
            .boolean("reduce_only", false)
            .decimal("filled_quantity", udec(0, 3))
            .int64("events", 0)
            .timestamp("ts_created", at(1ms));
    }, 1ms));
}

TEST(RowWriterTest, APositionIsWrittenAtWhenItWasValued) {
    Position position(BTC, 1, 3);
    ASSERT_TRUE(position.apply(fill_of(*ClientOrderId::from("o-1"), OrderSide::Buy, 2000, 670000, 5ms)));
    const MarkedPosition marked(position, Price(671000, 1), 9ms);
    const auto line = line_of(marked);
    EXPECT_TRUE(line.starts_with("positions,instrument=BTCUSDT-LINEAR.BYBIT,side=long ")) << line;
    EXPECT_TRUE(line.ends_with(" 9000000n\n")) << line;
    // Valued at the mark, what it would make closed there.
    ASSERT_TRUE(marked.unrealized_pnl());
    IlpBuffer pnl(IlpVersion::v3);
    ASSERT_TRUE(pnl.table("x").decimal("unrealized_pnl", dec(marked.unrealized_pnl()->raw(), marked.unrealized_pnl()->precision())).at_now());
    const auto column = std::string(pnl.data()).substr(2, pnl.size() - 3); // "unrealized_pnl==..." alone
    EXPECT_NE(line.find(column), std::string::npos);
}

TEST(RowWriterTest, ACountNoLongHoldsRefusesTheLine) {
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(write_row(buffer, test_types::Counted{.count = 7, .ts_local = 1ms}));
    const auto refused = write_row(buffer, test_types::Counted{.count = std::numeric_limits<std::uint64_t>::max(), .ts_local = 2ms});
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, QuestErrc::out_of_range);
    EXPECT_EQ(refused.error().detail, "count");
    // The line is taken out whole, and the next is written as if it never was.
    ASSERT_TRUE(write_row(buffer, test_types::Counted{.count = 8, .ts_local = 3ms}));
    EXPECT_EQ(buffer.data(), "counted count=7i 1000000n\ncounted count=8i 3000000n\n");
}
