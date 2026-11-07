#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/MarkedPosition.h"
#include "model/position/Position.h"
#include "model/schema/Schema.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/decimal/DynamicPrecision.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    // What each type has a schema for: written, and read back.
    static_assert(MadeFromFields<TradeTick> && MadeFromFields<QuoteTick> && MadeFromFields<FundingRate>);
    static_assert(MadeFromFields<Bar> && MadeFromFields<OrderBookDeltas> && MadeFromFields<Liquidation>);
    static_assert(HasSchema<OrderFilled> && !MadeFromFields<OrderFilled>); // its currency's precision is not shown
    static_assert(HasSchema<MarkedPosition> && !MadeFromFields<MarkedPosition>); // made of fills
    static_assert(!HasSchema<Position>); // shown marked
    // A list is shown as a view of what the item holds, and built of a vector.
    static_assert(std::is_same_v<FieldValue<OrderBookDeltas, std::tuple_element_t<5, decltype(Schema<OrderBookDeltas>::fields)>>, std::span<const OrderBookDelta>>);
    static_assert(std::is_same_v<ReadValue<std::span<const OrderBookDelta>>, std::vector<OrderBookDelta>>);

    // The values its fields read are the model's own types, for each format to write as it does.
    static_assert(std::is_same_v<FieldValue<TradeTick, std::tuple_element_t<1, decltype(Schema<TradeTick>::fields)>>, Price<>>);
    static_assert(std::is_same_v<FieldValue<TradeTick, std::tuple_element_t<3, decltype(Schema<TradeTick>::fields)>>, AggressorSide>);
    static_assert(std::is_same_v<FieldValue<FundingRate, std::tuple_element_t<3, decltype(Schema<FundingRate>::fields)>>, std::optional<Price<>>>);
}

TEST(SchemaTest, FieldsAreNamedInTheirOrder) {
    constexpr auto trade = field_names<TradeTick>();
    EXPECT_EQ(trade, (std::array<std::string_view, 7>{"instrument", "price", "size", "aggressor", "trade_id", "ts_venue", "ts_local"}));
    constexpr auto quote = field_names<QuoteTick>();
    EXPECT_EQ(quote, (std::array<std::string_view, 7>{"instrument", "bid", "ask", "bid_size", "ask_size", "ts_venue", "ts_local"}));
    EXPECT_EQ(field_names<FundingRate>()[3], "mark_price");
    constexpr auto liquidation = field_names<Liquidation>();
    EXPECT_EQ(liquidation, (std::array<std::string_view, 6>{"instrument", "side", "price", "size", "ts_venue", "ts_local"}));
    EXPECT_EQ(field_names<OrderFilled>().size(), 12u);
    EXPECT_EQ(Schema<TradeTick>::name, "trade");
}

TEST(SchemaTest, AFieldReadsItsValue) {
    const auto trade = *TradeTick::from(BTC, Price<>(670005, 1), Quantity<>(2, 3), AggressorSide::Buyer, "t-1", 1ms, 2ms);
    const auto& fields = Schema<TradeTick>::fields;
    EXPECT_EQ(std::get<0>(fields).get(trade), BTC);
    EXPECT_EQ(std::get<1>(fields).get(trade), Price<>(670005, 1));
    EXPECT_EQ(std::get<3>(fields).get(trade), AggressorSide::Buyer);
    EXPECT_EQ(std::get<3>(fields).values.size(), 3u); // every aggressor, to read one back by
    EXPECT_EQ(std::get<4>(fields).get(trade), "t-1");
    EXPECT_EQ(std::get<6>(fields).get(trade), 2ms);
}

TEST(SchemaTest, MakeBuildsThroughTheTypesOwnChecks) {
    const auto trade = Schema<TradeTick>::make(BTC, Price<>(670005, 1), Quantity<>(2, 3), AggressorSide::Seller, "t-1", 1ms, 2ms);
    ASSERT_TRUE(trade);
    EXPECT_EQ(trade->trade_id(), "t-1");
    EXPECT_EQ(Schema<TradeTick>::make(BTC, Price<>(1, 1), Quantity<>(1, 3), AggressorSide::Buyer, "", 1ms, 2ms).error(), FieldError{"trade_id"});

    const auto quote = Schema<QuoteTick>::make(BTC, Price<>(670000, 1), Price<>(670005, 1), Quantity<>(1, 3), Quantity<>(2, 3), 1ms, 2ms);
    ASSERT_TRUE(quote);
    EXPECT_EQ(quote->ask(), Price<>(670005, 1));
    EXPECT_EQ(Schema<QuoteTick>::make(BTC, Price<>(670000, 1), Price<>(6700050, 2), Quantity<>(1, 3), Quantity<>(2, 3), 1ms, 2ms).error(), FieldError{"ask"});
    EXPECT_EQ(Schema<QuoteTick>::make(BTC, Price<>(670000, 1), Price<>(670005, 1), Quantity<>(1, 3), Quantity<>(2, 4), 1ms, 2ms).error(), FieldError{"ask_size"});
    EXPECT_EQ(Schema<QuoteTick>::make(BTC, Price<>(670005, 1), Price<>(670000, 1), Quantity<>(1, 3), Quantity<>(2, 3), 1ms, 2ms).error(), FieldError{"ask"}) << "crossed";

    const auto funding = Schema<FundingRate>::make(BTC, Rate<>(1, 4), 8h, std::nullopt, 1ms, 2ms);
    ASSERT_TRUE(funding);
    EXPECT_FALSE(funding->mark_price());

    const auto liquidation = Schema<Liquidation>::make(BTC, PositionSide::Short, Price<>(670005, 1), Quantity<>(2, 3), 1ms, 2ms);
    ASSERT_TRUE(liquidation);
    EXPECT_EQ(liquidation->side(), PositionSide::Short);
    EXPECT_EQ(Schema<Liquidation>::make(BTC, PositionSide::Flat, Price<>(1, 1), Quantity<>(1, 3), 1ms, 2ms).error(), FieldError{"side"});
    EXPECT_EQ(Schema<Liquidation>::make(BTC, PositionSide::Long, Price<>(1, 1), Quantity<>(0, 3), 1ms, 2ms).error(), FieldError{"size"});
}

TEST(SchemaTest, ABarIsMadeOfTheTypeItsReaderGives) {
    const auto type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    const auto other = *BarType::from("BTCUSDT-LINEAR.BYBIT-5-MINUTE-LAST-EXTERNAL");
    const auto bar = Schema<Bar>::make(type, type, Price<>(10, 1), Price<>(12, 1), Price<>(9, 1), Price<>(11, 1), Quantity<>(5, 3), 1ms, 2ms);
    ASSERT_TRUE(bar);
    EXPECT_EQ(&bar->bar_type(), &type); // the one given, which outlives it, not the one read
    EXPECT_EQ(Schema<Bar>::make(type, other, Price<>(10, 1), Price<>(12, 1), Price<>(9, 1), Price<>(11, 1), Quantity<>(5, 3), 1ms, 2ms).error(), FieldError{"bar_type"});
    EXPECT_EQ(Schema<Bar>::make(type, type, Price<>(10, 1), Price<>(12, 1), Price<>(90, 2), Price<>(11, 1), Quantity<>(5, 3), 1ms, 2ms).error(), FieldError{"low"});
    EXPECT_EQ(Schema<Bar>::make(type, type, Price<>(10, 1), Price<>(8, 1), Price<>(9, 1), Price<>(11, 1), Quantity<>(5, 3), 1ms, 2ms).error(), FieldError{"high"});
}

TEST(SchemaTest, ABookRefusesAPrecisionThatIsNone) {
    EXPECT_EQ(Schema<OrderBookDeltas>::make(BTC, true, 0, DYNAMIC_PRECISION, 3, {}, 1ms, 2ms).error(), FieldError{"price_precision"});
    EXPECT_EQ(Schema<OrderBookDeltas>::make(BTC, true, 0, 1, DYNAMIC_PRECISION, {}, 1ms, 2ms).error(), FieldError{"size_precision"});
    EXPECT_EQ(Schema<OrderBookDeltas>::make(BTC, false, 0, 1, 3, {OrderBookDelta::add(BookSide::Bid, Price<>(1, 2), Quantity<>(1, 3))}, 1ms, 2ms).error(), FieldError{"deltas"});
    EXPECT_TRUE(Schema<OrderBookDeltas>::make(BTC, true, 7, 1, 3, {}, 1ms, 2ms));
}

TEST(SchemaTest, AMarkThePositionCannotBeValuedAtIsNone) {
    const Position flat(BTC, 1, 3);
    const MarkedPosition at(flat, Price<>(670000, 1));
    EXPECT_EQ(at.mark(), Price<>(670000, 1));
    EXPECT_EQ(at.unrealized_pnl(), Money<>(0, 4));
    const MarkedPosition finer(flat, Price<>(6700000, 2)); // not at the instrument's precision
    EXPECT_FALSE(finer.mark());
    EXPECT_FALSE(finer.unrealized_pnl());
}
