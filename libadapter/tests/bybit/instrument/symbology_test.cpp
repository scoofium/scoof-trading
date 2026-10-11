#include <gtest/gtest.h>

#include <string>

#include "adapter/bybit/instrument/Symbology.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::BarAggregation;
    using scoof::BarSpecification;
    using scoof::InstrumentId;
    using scoof::PriceType;
    using scoof::adapter::bybit::bar_specification;
    using scoof::adapter::bybit::bybit_symbol;
    using scoof::adapter::bybit::instrument_id;
    using scoof::adapter::bybit::kline_interval;

    BarSpecification spec(const char* text) {
        return *BarSpecification::from(text);
    }
}

TEST(BybitSymbologyTest, IdsNameTheCategory) {
    EXPECT_EQ(instrument_id(api::Category::Linear, "BTCUSDT")->value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(instrument_id(api::Category::Spot, "BTCUSDT")->value(), "BTCUSDT-SPOT.BYBIT");
    EXPECT_EQ(instrument_id(api::Category::Inverse, "BTCUSDH25")->value(), "BTCUSDH25-INVERSE.BYBIT");
    EXPECT_EQ(instrument_id(api::Category::Option, "BTC-29DEC23-80000-C")->value(), "BTC-29DEC23-80000-C-OPTION.BYBIT");
    EXPECT_FALSE(instrument_id(api::Category::Linear, ""));
    EXPECT_FALSE(instrument_id(api::Category::Linear, std::string(60, 'X'))); // longer than an id holds
}

TEST(BybitSymbologyTest, SymbolsAreReadBackFromIds) {
    const auto linear = *instrument_id(api::Category::Linear, "BTCUSDT");
    const auto symbol = bybit_symbol(linear);
    ASSERT_TRUE(symbol);
    EXPECT_EQ(symbol->category, api::Category::Linear);
    EXPECT_EQ(symbol->symbol, "BTCUSDT");

    // Option symbols have dashes of their own; the category is after the last.
    const auto option = *instrument_id(api::Category::Option, "BTC-29DEC23-80000-C");
    EXPECT_EQ(bybit_symbol(option)->symbol, "BTC-29DEC23-80000-C");
    EXPECT_EQ(bybit_symbol(option)->category, api::Category::Option);
}

TEST(BybitSymbologyTest, OtherIdsAreNotBybits) {
    EXPECT_FALSE(bybit_symbol(*InstrumentId::from("BTCUSDT-LINEAR.OKX")));
    EXPECT_FALSE(bybit_symbol(*InstrumentId::from("BTCUSDT.BYBIT")));
    EXPECT_FALSE(bybit_symbol(*InstrumentId::from("BTCUSDT-PERP.BYBIT")));
    EXPECT_FALSE(bybit_symbol(*InstrumentId::from("-LINEAR.BYBIT")));
}

TEST(BybitSymbologyTest, BarsMapToKlineIntervalsByTheirSpan) {
    EXPECT_EQ(kline_interval(spec("1-MINUTE-LAST")), api::KlineInterval::Minute1);
    EXPECT_EQ(kline_interval(spec("15-MINUTE-LAST")), api::KlineInterval::Minute15);
    EXPECT_EQ(kline_interval(spec("1-HOUR-LAST")), api::KlineInterval::Hour1);
    EXPECT_EQ(kline_interval(spec("60-MINUTE-LAST")), api::KlineInterval::Hour1);
    EXPECT_EQ(kline_interval(spec("720-MINUTE-LAST")), api::KlineInterval::Hour12);
    EXPECT_EQ(kline_interval(spec("1-DAY-LAST")), api::KlineInterval::Day);
    EXPECT_EQ(kline_interval(spec("24-HOUR-LAST")), api::KlineInterval::Day);

    EXPECT_FALSE(kline_interval(spec("2-MINUTE-LAST")));  // no such kline
    EXPECT_FALSE(kline_interval(spec("1-MINUTE-BID")));   // klines are of trades
    EXPECT_FALSE(kline_interval(spec("100-TICK-LAST")));  // not by time
    EXPECT_FALSE(kline_interval(spec("2-DAY-LAST")));
}

TEST(BybitSymbologyTest, IntervalsMapBackInTheirOwnUnit) {
    EXPECT_EQ(bar_specification(api::KlineInterval::Minute5), spec("5-MINUTE-LAST"));
    EXPECT_EQ(bar_specification(api::KlineInterval::Hour4), spec("4-HOUR-LAST"));
    EXPECT_EQ(bar_specification(api::KlineInterval::Day), spec("1-DAY-LAST"));
    EXPECT_FALSE(bar_specification(api::KlineInterval::Week));
    EXPECT_FALSE(bar_specification(api::KlineInterval::Month));

    for (const auto interval: {api::KlineInterval::Minute1, api::KlineInterval::Minute30, api::KlineInterval::Hour2, api::KlineInterval::Hour12}) {
        EXPECT_EQ(kline_interval(*bar_specification(interval)), interval);
    }
}

TEST(BybitSymbologyTest, LongSymbolsFitUpToTheIdsLength) {
    EXPECT_EQ(instrument_id(api::Category::Linear, "1000PEPEUSDT")->value(), "1000PEPEUSDT-LINEAR.BYBIT");
    EXPECT_FALSE(instrument_id(api::Category::Linear, std::string(40, 'X'))); // with "-LINEAR.BYBIT", past InstrumentId::MAX_LEN
    EXPECT_FALSE(instrument_id(api::Category::Linear, ""));
}
