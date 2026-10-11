#include <gtest/gtest.h>

#include <string>

#include "adapter/okx/instrument/Symbology.h"

namespace {
    using scoof::BarSpecification;
    using scoof::InstrumentId;
    using scoof::adapter::okx::bar_specification;
    using scoof::adapter::okx::candle_bar;
    using scoof::adapter::okx::inst_id;
    using scoof::adapter::okx::instrument_id;

    BarSpecification spec(const std::string& text) {
        return *BarSpecification::from(text);
    }
}

TEST(OkxSymbologyTest, IdsAreOkxsWithTheVenue) {
    EXPECT_EQ(instrument_id("BTC-USDT-SWAP")->value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(instrument_id("BTC-USD-231229-80000-C")->value(), "BTC-USD-231229-80000-C.OKX");
    EXPECT_EQ(inst_id(*InstrumentId::from("BTC-USDT.OKX")), "BTC-USDT");
    EXPECT_FALSE(inst_id(*InstrumentId::from("BTC-USDT.BYBIT")));
    EXPECT_FALSE(instrument_id(""));
}

TEST(OkxSymbologyTest, BarsMapToCandlesByTheirSpan) {
    EXPECT_EQ(candle_bar(spec("1-SECOND-LAST")), "1s");
    EXPECT_EQ(candle_bar(spec("1-MINUTE-LAST")), "1m");
    EXPECT_EQ(candle_bar(spec("15-MINUTE-LAST")), "15m");
    EXPECT_EQ(candle_bar(spec("60-MINUTE-LAST")), "1H");
    EXPECT_EQ(candle_bar(spec("4-HOUR-LAST")), "4H");
    // From 6 hours on, aligned to UTC, not to Hong Kong time as OKX's own are.
    EXPECT_EQ(candle_bar(spec("6-HOUR-LAST")), "6Hutc");
    EXPECT_EQ(candle_bar(spec("1-DAY-LAST")), "1Dutc");
    EXPECT_EQ(candle_bar(spec("24-HOUR-LAST")), "1Dutc");
    EXPECT_FALSE(candle_bar(spec("1-MINUTE-BID"))) << "candles are of trades";
    EXPECT_FALSE(candle_bar(spec("7-MINUTE-LAST")));
    EXPECT_FALSE(candle_bar(spec("7-DAY-LAST"))) << "weekly candles start on Monday, not every 7 days from the epoch";
    EXPECT_FALSE(candle_bar(spec("100-TICK-LAST")));
}

TEST(OkxSymbologyTest, CandlesMapBackInTheirOwnUnit) {
    EXPECT_EQ(bar_specification("5m"), spec("5-MINUTE-LAST"));
    EXPECT_EQ(bar_specification("2H"), spec("2-HOUR-LAST"));
    EXPECT_EQ(bar_specification("12Hutc"), spec("12-HOUR-LAST"));
    EXPECT_FALSE(bar_specification("6H")) << "aligned to Hong Kong time";
    EXPECT_FALSE(bar_specification("1W"));
}
