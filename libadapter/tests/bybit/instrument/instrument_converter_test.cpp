#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <variant>

#include "adapter/bybit/details/InstrumentConverter.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Currencies;
    using scoof::Currency;
    using scoof::CryptoFuture;
    using scoof::CryptoPerpetual;
    using scoof::CurrencyPair;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::bybit::details::SkipReason;
    using scoof::adapter::bybit::details::to_instrument;
    using scoof::protocol::Decimal;
    using namespace std::chrono_literals;

    Decimal decimal(const std::int64_t raw, const scoof::FixedPrecision precision) {
        return Decimal(raw, precision);
    }

    // BTCUSDT, linear perpetual, as instruments-info lists it.
    api::InstrumentInfo linear_btc() {
        api::InstrumentInfo info;
        info.symbol = "BTCUSDT";
        info.status = api::InstrumentStatus::Trading;
        info.base_coin = "BTC";
        info.quote_coin = "USDT";
        info.settle_coin = "USDT";
        info.contract_type = api::ContractType::LinearPerpetual;
        info.tick_size = decimal(10, 2);
        info.qty_step = decimal(1, 3);
        info.min_order_qty = decimal(1, 3);
        info.max_order_qty = decimal(1190000, 3);
        info.max_market_order_qty = decimal(119000, 3);
        info.min_notional = decimal(5, 0);
        info.launch_time = 1585526400000ms;
        return info;
    }

    class InstrumentConverterTest: public testing::Test {
    protected:
        void SetUp() override {
            for (const char* symbol: {"BTC", "USDT", "USD", "USDC"}) {
                currencies.add(*Currency::from(8, symbol));
            }
        }

        Currencies currencies;
    };
}

TEST_F(InstrumentConverterTest, LinearPerpetual) {
    const auto instrument = to_instrument(api::Category::Linear, linear_btc(), currencies);
    ASSERT_TRUE(instrument);
    const auto* perpetual = std::get_if<CryptoPerpetual>(&*instrument);
    ASSERT_NE(perpetual, nullptr);
    EXPECT_EQ(perpetual->spec().id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(perpetual->spec().price_increment(), Price<>(10, 2));
    EXPECT_EQ(perpetual->spec().size_increment(), Quantity<>(1, 3));
    EXPECT_EQ(perpetual->spec().min_quantity(), Quantity<>(1, 3));
    EXPECT_EQ(perpetual->spec().max_quantity(), Quantity<>(1190000, 3));
    EXPECT_EQ(perpetual->spec().max_market_quantity(), Quantity<>(119000, 3));
    EXPECT_EQ(perpetual->spec().min_notional(), Money<>(5, 0));
    EXPECT_EQ(perpetual->base_currency().symbol(), "BTC");
    EXPECT_EQ(perpetual->settlement_currency().symbol(), "USDT");
    EXPECT_EQ(perpetual->contract_size(), Quantity<>(1, 0)); // sized in the base coin, as the model sizes it
}

TEST_F(InstrumentConverterTest, SpotPairKeepsAFinerMaximum) {
    api::InstrumentInfo info = linear_btc();
    info.settle_coin = "";
    info.contract_type.reset();
    info.qty_step = decimal(1, 6);            // basePrecision
    info.max_order_qty = decimal(7173956243, 8); // finer than the step, as Bybit lists it
    info.max_market_order_qty = decimal(120, 0);
    const auto instrument = to_instrument(api::Category::Spot, info, currencies);
    ASSERT_TRUE(instrument);
    const auto* pair = std::get_if<CurrencyPair>(&*instrument);
    ASSERT_NE(pair, nullptr);
    EXPECT_EQ(pair->spec().id().value(), "BTCUSDT-SPOT.BYBIT");
    EXPECT_EQ(pair->spec().size_precision(), 6);
    EXPECT_EQ(pair->spec().max_quantity(), Quantity<>(7173956243, 8));
    EXPECT_EQ(pair->spec().max_market_quantity(), Quantity<>(120, 0));
    EXPECT_EQ(pair->quote_currency().symbol(), "USDT");
}

TEST_F(InstrumentConverterTest, LinearFutureExpires) {
    api::InstrumentInfo info = linear_btc();
    info.symbol = "BTCUSDT-28MAR25";
    info.contract_type = api::ContractType::LinearFutures;
    info.launch_time = 1724227200000ms;
    info.delivery_time = 1743148800000ms;
    const auto instrument = to_instrument(api::Category::Linear, info, currencies);
    ASSERT_TRUE(instrument);
    const auto* future = std::get_if<CryptoFuture>(&*instrument);
    ASSERT_NE(future, nullptr);
    EXPECT_EQ(future->settlement_currency().symbol(), "USDT");
    EXPECT_EQ(future->activation(), 1724227200000ms);
    EXPECT_EQ(future->expiration(), 1743148800000ms);
}

TEST_F(InstrumentConverterTest, InverseContractsAreUnsupported) {
    api::InstrumentInfo info = linear_btc();
    info.symbol = "BTCUSDH25";
    info.quote_coin = "USD";
    info.settle_coin = "";
    info.contract_type = api::ContractType::InverseFutures;
    info.launch_time = 1724227200000ms;
    info.delivery_time = 1743148800000ms;
    EXPECT_EQ(to_instrument(api::Category::Inverse, info, currencies).error(), SkipReason::unsupported);
}

TEST_F(InstrumentConverterTest, WhatIsSkippedAndWhy) {
    EXPECT_EQ(to_instrument(api::Category::Option, linear_btc(), currencies).error(), SkipReason::unsupported);

    api::InstrumentInfo closed = linear_btc();
    closed.status = api::InstrumentStatus::Closed;
    EXPECT_EQ(to_instrument(api::Category::Linear, closed, currencies).error(), SkipReason::closed);

    api::InstrumentInfo no_tick = linear_btc();
    no_tick.tick_size = decimal(0, 2);
    EXPECT_EQ(to_instrument(api::Category::Linear, no_tick, currencies).error(), SkipReason::invalid);

    api::InstrumentInfo unknown_coin = linear_btc();
    unknown_coin.base_coin = "DOGE";
    EXPECT_EQ(to_instrument(api::Category::Linear, unknown_coin, currencies).error(), SkipReason::invalid);

    api::InstrumentInfo undated = linear_btc();
    undated.contract_type = api::ContractType::LinearFutures; // without a delivery time
    EXPECT_EQ(to_instrument(api::Category::Linear, undated, currencies).error(), SkipReason::invalid);

    api::InstrumentInfo negative = linear_btc();
    negative.min_order_qty = decimal(-1, 3);
    EXPECT_EQ(to_instrument(api::Category::Linear, negative, currencies).error(), SkipReason::invalid);
}
