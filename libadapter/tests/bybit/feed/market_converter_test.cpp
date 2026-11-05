#include <gtest/gtest.h>

#include <chrono>

#include "adapter/bybit/details/MarketConverter.h"

namespace {
    namespace api = scoof::bybit;
    using namespace scoof::adapter::bybit::details;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::protocol::Decimal;
    using namespace std::chrono_literals;

    // BTCUSDT-LINEAR: prices at 0.10, sizes at 0.001.
    const scoof::InstrumentSpec SPEC = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3));
}

TEST(MarketConverterTest, QuoteIsAtTheInstrumentsPrecisions) {
    // As Bybit writes them: "16493.5" and "0.006".
    const auto quote = to_quote(SPEC, {Decimal(164935, 1), Decimal(6, 3)}, {Decimal(16611, 0), Decimal(29, 3)}, 100ms, 105ms);
    ASSERT_TRUE(quote);
    EXPECT_EQ(quote->instrument_id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(quote->bid(), Price<>(1649350, 2));
    EXPECT_EQ(quote->ask(), Price<>(1661100, 2));
    EXPECT_EQ(quote->bid_size(), Quantity<>(6, 3));
    EXPECT_EQ(quote->ask_size(), Quantity<>(29, 3));
    EXPECT_EQ(quote->ts_venue(), 100ms);
    EXPECT_EQ(quote->ts_local(), 105ms);
}

TEST(MarketConverterTest, ValuesFinerThanTheInstrumentAreRejected) {
    EXPECT_FALSE(to_quote(SPEC, {Decimal(1649355, 3), Decimal(6, 3)}, {Decimal(16611, 0), Decimal(29, 3)}, 1ms, 1ms));
    EXPECT_FALSE(to_quote(SPEC, {Decimal(164935, 1), Decimal(-6, 3)}, {Decimal(16611, 0), Decimal(29, 3)}, 1ms, 1ms));
}

TEST(MarketConverterTest, TradeAggressorIsTheTaker) {
    api::PublicTrade trade;
    trade.time = 1672304486865ms;
    trade.symbol = "BTCUSDT";
    trade.side = api::Side::Sell;
    trade.size = Decimal(1, 3);
    trade.price = Decimal(165785, 1);
    trade.trade_id = "20f43950-d8dd-5b31-9112-a178eb6023af";
    const auto tick = to_trade(SPEC, trade, 2ms);
    ASSERT_TRUE(tick);
    EXPECT_EQ(tick->aggressor(), scoof::AggressorSide::Seller);
    EXPECT_EQ(tick->price(), Price<>(1657850, 2));
    EXPECT_EQ(tick->size(), Quantity<>(1, 3));
    EXPECT_EQ(tick->trade_id(), "20f43950-d8dd-5b31-9112-a178eb6023af");
    EXPECT_EQ(tick->ts_venue(), 1672304486865ms);

    trade.trade_id = std::string(40, 'x'); // longer than a TradeTick holds
    EXPECT_FALSE(to_trade(SPEC, trade, 2ms));
}

TEST(MarketConverterTest, OnlyClosedKlinesAreBars) {
    const auto type = *scoof::BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    api::Kline kline;
    kline.start = 1672324800000ms;
    kline.end = 1672324859999ms;
    kline.open = Decimal(166495, 1);
    kline.high = Decimal(16677, 0);
    kline.low = Decimal(16608, 0);
    kline.close = Decimal(16677, 0);
    kline.volume = Decimal(2081, 3);
    kline.confirm = false;
    EXPECT_FALSE(to_bar(SPEC, type, kline, 3ms));

    kline.confirm = true;
    const auto bar = to_bar(SPEC, type, kline, 3ms);
    ASSERT_TRUE(bar);
    EXPECT_EQ(&bar->bar_type(), &type);
    EXPECT_EQ(bar->open(), Price<>(1664950, 2));
    EXPECT_EQ(bar->high(), Price<>(1667700, 2));
    EXPECT_EQ(bar->volume(), Quantity<>(2081, 3));
    EXPECT_EQ(bar->ts_venue(), 1672324860000ms); // when it closed
}
