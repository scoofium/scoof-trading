#include <gtest/gtest.h>

#include <string>

#include "adapter/binance/instrument/Symbology.h"

namespace {
    namespace api = scoof::binance;
    using scoof::BarSpecification;
    using scoof::InstrumentId;
    using scoof::adapter::binance::bar_specification;
    using scoof::adapter::binance::binance_symbol;
    using scoof::adapter::binance::instrument_id;
    using scoof::adapter::binance::kline_interval;

    BarSpecification spec(const char* text) {
        return *BarSpecification::from(text);
    }
}

TEST(BinanceSymbologyTest, IdsNameTheMarket) {
    EXPECT_EQ(instrument_id("BTCUSDT")->value(), "BTCUSDT-LINEAR.BINANCE");
    EXPECT_EQ(instrument_id("BTCUSDT_261225")->value(), "BTCUSDT_261225-LINEAR.BINANCE");
    EXPECT_FALSE(instrument_id(""));
    EXPECT_FALSE(instrument_id(std::string(60, 'X'))); // longer than an id holds
}

TEST(BinanceSymbologyTest, SymbolsAreReadBackFromIds) {
    EXPECT_EQ(binance_symbol(*instrument_id("BTCUSDT")), "BTCUSDT");
    EXPECT_EQ(binance_symbol(*instrument_id("BTCUSDT_261225")), "BTCUSDT_261225");
}

TEST(BinanceSymbologyTest, OtherIdsAreNotBinances) {
    EXPECT_FALSE(binance_symbol(*InstrumentId::from("BTCUSDT-LINEAR.BYBIT")));
    EXPECT_FALSE(binance_symbol(*InstrumentId::from("BTCUSDT.BINANCE")));
    EXPECT_FALSE(binance_symbol(*InstrumentId::from("BTCUSDT-SPOT.BINANCE"))); // not a market served yet
    EXPECT_FALSE(binance_symbol(*InstrumentId::from("-LINEAR.BINANCE")));
}

TEST(BinanceSymbologyTest, BarsMapToKlineIntervalsByTheirSpan) {
    EXPECT_EQ(kline_interval(spec("1-MINUTE-LAST")), api::KlineInterval::Minute1);
    EXPECT_EQ(kline_interval(spec("60-MINUTE-LAST")), api::KlineInterval::Hour1);
    EXPECT_EQ(kline_interval(spec("8-HOUR-LAST")), api::KlineInterval::Hour8);
    EXPECT_EQ(kline_interval(spec("24-HOUR-LAST")), api::KlineInterval::Day1);
    EXPECT_FALSE(kline_interval(spec("2-MINUTE-LAST")));
    EXPECT_FALSE(kline_interval(spec("3-DAY-LAST")));  // Binance's 3d klines are left out
    EXPECT_FALSE(kline_interval(spec("1-MINUTE-BID"))); // klines are of traded prices
}

TEST(BinanceSymbologyTest, KlineIntervalsAsBars) {
    EXPECT_EQ(bar_specification(api::KlineInterval::Minute5)->to_string(), "5-MINUTE-LAST");
    EXPECT_EQ(bar_specification(api::KlineInterval::Hour8)->to_string(), "8-HOUR-LAST");
    EXPECT_EQ(bar_specification(api::KlineInterval::Day1)->to_string(), "1-DAY-LAST");
    EXPECT_FALSE(bar_specification(api::KlineInterval::Week1));
    EXPECT_FALSE(bar_specification(api::KlineInterval::Month1));
}
