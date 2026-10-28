#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>
#include <string_view>
#include <type_traits>

#include "model/bar/Bar.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "model/schema/Schema.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    // What each type has a schema for: written, and read back.
    static_assert(MadeFromFields<TradeTick> && MadeFromFields<QuoteTick> && MadeFromFields<FundingRate>);
    static_assert(HasSchema<OrderFilled> && !MadeFromFields<OrderFilled>); // its currency's precision is not shown
    static_assert(!HasSchema<Bar> && !HasSchema<Position>);

    // The values its fields read are the model's own types, for each format to write as it does.
    static_assert(std::is_same_v<FieldValue<TradeTick, std::tuple_element_t<1, decltype(Schema<TradeTick>::fields)>>, Price<>>);
    static_assert(std::is_same_v<FieldValue<TradeTick, std::tuple_element_t<3, decltype(Schema<TradeTick>::fields)>>, AggressorSide>);
    static_assert(std::is_same_v<FieldValue<FundingRate, std::tuple_element_t<3, decltype(Schema<FundingRate>::fields)>>, std::optional<Price<>>>);
}

TEST(SchemaTest, FieldsAreNamedInTheirOrder) {
    constexpr auto trade = field_names<TradeTick>();
    EXPECT_EQ(trade, (std::array<std::string_view, 7>{"instrument", "price", "size", "aggressor", "trade_id", "ts_event", "ts_init"}));
    constexpr auto quote = field_names<QuoteTick>();
    EXPECT_EQ(quote, (std::array<std::string_view, 7>{"instrument", "bid", "ask", "bid_size", "ask_size", "ts_event", "ts_init"}));
    EXPECT_EQ(field_names<FundingRate>()[3], "mark_price");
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

    const auto funding = Schema<FundingRate>::make(BTC, Rate<>(1, 4), 8h, std::nullopt, 1ms, 2ms);
    ASSERT_TRUE(funding);
    EXPECT_FALSE(funding->mark_price());
}
