// Tests for bars, their types and specifications, and trade ticks.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

namespace {
    using scoof::AggregationSource;
    using scoof::Bar;
    using scoof::BarAggregation;
    using scoof::BarSpecification;
    using scoof::BarType;
    using scoof::Price;
    using scoof::PriceType;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    constexpr auto BTCUSDT = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    Bar bar(const BarType& type, const std::int64_t close, const std::chrono::milliseconds ts) {
        return *Bar::from(type, Price<>(100, 1), Price<>(200, 1), Price<>(50, 1), Price<>(close, 1), Quantity<>(1, 0), ts, ts);
    }
}

// Bars, and the engine's variants holding them, can be assigned: sorted, kept in vectors.
static_assert(std::is_copy_assignable_v<Bar>);
static_assert(std::is_copy_assignable_v<std::variant<scoof::QuoteTick, scoof::TradeTick, Bar>>);

TEST(BarSpecification, IsWrittenAndReadBack) {
    const auto spec = BarSpecification::from("15-MINUTE-LAST");
    ASSERT_TRUE(spec);
    EXPECT_EQ(spec->step(), 15u);
    EXPECT_EQ(spec->aggregation(), BarAggregation::Minute);
    EXPECT_EQ(spec->price_type(), PriceType::Last);
    EXPECT_TRUE(spec->is_time_aggregated());
    EXPECT_EQ(spec->interval(), 15min);
    EXPECT_EQ(spec->to_string(), "15-MINUTE-LAST");
    EXPECT_FALSE(BarSpecification::from("100-TICK-MID")->is_time_aggregated());
}

TEST(BarSpecification, OnlyTheWrittenFormIsRead) {
    for (const auto* text: {"", "15", "15-MINUTE", "15-MINUTE-LAST-X", "0-MINUTE-LAST", "-1-MINUTE-LAST", "+1-MINUTE-LAST", "1-minute-LAST", "1-MINUTE-CLOSE",
                            "1.5-MINUTE-LAST", "99999999999999999999-TICK-LAST"}) {
        EXPECT_FALSE(BarSpecification::from(text)) << text;
    }
    // Leading zeros would be a second key for the same bars, as to_string() drops them.
    EXPECT_FALSE(BarSpecification::from("01-MINUTE-LAST"));
    EXPECT_FALSE(BarSpecification::from("007-TICK-LAST"));
    // A span too long to count in milliseconds.
    EXPECT_FALSE(BarSpecification::from(200'000'000'000'000, BarAggregation::Day, PriceType::Last));
}

TEST(BarType, IsWrittenAndReadBackWithDashesInTheInstrument) {
    const std::string text = "BTC-27DEC24-80000-C-OPTION.BYBIT-1-HOUR-BID-INTERNAL";
    const auto type = BarType::from(text);
    ASSERT_TRUE(type);
    EXPECT_EQ(type->instrument_id().value(), "BTC-27DEC24-80000-C-OPTION.BYBIT");
    EXPECT_EQ(type->spec(), *BarSpecification::from("1-HOUR-BID"));
    EXPECT_EQ(type->source(), AggregationSource::Internal);
    EXPECT_EQ(type->to_string(), text);
    EXPECT_EQ(std::hash<BarType>{}(*type), std::hash<BarType>{}(*BarType::from(text)));
    for (const auto* bad: {"BTCUSDT.BYBIT-1-MINUTE-LAST", "BTCUSDT-1-MINUTE-LAST-EXTERNAL", "-1-MINUTE-LAST-EXTERNAL", "BTCUSDT.BYBIT-01-MINUTE-LAST-EXTERNAL"}) {
        EXPECT_FALSE(BarType::from(bad)) << bad;
    }
}

TEST(Bar, PricesMustBoundEachOther) {
    const BarType type(BTCUSDT, *BarSpecification::from("1-MINUTE-LAST"));
    EXPECT_TRUE(Bar::from(type, Price<>(10, 1), Price<>(12, 1), Price<>(9, 1), Price<>(11, 1), Quantity<>(1, 0), 0ms, 0ms));
    EXPECT_FALSE(Bar::from(type, Price<>(10, 1), Price<>(12, 1), Price<>(9, 1), Price<>(13, 1), Quantity<>(1, 0), 0ms, 0ms)) << "close above high";
    EXPECT_FALSE(Bar::from(type, Price<>(8, 1), Price<>(12, 1), Price<>(9, 1), Price<>(11, 1), Quantity<>(1, 0), 0ms, 0ms)) << "open below low";
    EXPECT_FALSE(Bar::from(type, Price<>(10, 1), Price<>(120, 2), Price<>(9, 1), Price<>(11, 1), Quantity<>(1, 0), 0ms, 0ms)) << "mixed precisions";
}

TEST(Bar, BarsSortAndKeepTheirType) {
    const BarType minute(BTCUSDT, *BarSpecification::from("1-MINUTE-LAST"));
    const BarType hour(BTCUSDT, *BarSpecification::from("1-HOUR-LAST"));
    std::vector<Bar> bars{bar(hour, 150, 3ms), bar(minute, 110, 1ms), bar(minute, 120, 2ms)};
    std::ranges::sort(bars, {}, &Bar::ts_venue);
    EXPECT_EQ(bars[0].close(), Price<>(110, 1));
    EXPECT_EQ(&bars[2].bar_type(), &hour);
    bars[0] = bars[2];
    EXPECT_EQ(&bars[0].bar_type(), &hour);
}

TEST(TradeTick, TradeIdsMustFit) {
    const auto make = [](const std::string& id) {
        return scoof::TradeTick::from(BTCUSDT, Price<>(1, 0), Quantity<>(1, 0), scoof::AggressorSide::Buyer, id, 0ms, 0ms);
    };
    EXPECT_EQ(make("7e2ae69c-4edf-5800-a352-893d52b446aa")->trade_id(), "7e2ae69c-4edf-5800-a352-893d52b446aa");
    EXPECT_FALSE(make(""));
    EXPECT_FALSE(make(std::string(scoof::TradeTick::MAX_TRADE_ID_LEN + 1, 'x')));
}
