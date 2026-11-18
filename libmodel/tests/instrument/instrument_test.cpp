// Tests for the instruments, their spec, and the registries of instruments and currencies.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "model/domain/Currencies.h"
#include "model/domain/Currency.h"
#include "model/instrument/Instruments.h"

namespace {
    using scoof::Currencies;
    using scoof::Currency;
    using scoof::CryptoFuture;
    using scoof::CryptoPerpetual;
    using scoof::CurrencyPair;
    using scoof::InstrumentId;
    using scoof::InstrumentSpec;
    using scoof::Instruments;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using namespace std::chrono_literals;

    InstrumentId id(const char* value) {
        return *InstrumentId::from(value);
    }

    const Currency BTC = *Currency::from(8, "BTC");
    const Currency USDT = *Currency::from(2, "USDT");
    const Currency USD = *Currency::from(2, "USD");

    // BTCUSDT-LINEAR as Bybit lists it: tick 0.10, step 0.001, orders of 0.001 to 1190.000,
    // and of at least 5 USDT.
    InstrumentSpec linear_spec(const char* value = "BTCUSDT-LINEAR.BYBIT") {
        return *InstrumentSpec::from(id(value), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1190000, 3), Money<>(5, 0));
    }
}

TEST(InstrumentSpec, PrecisionsAreThoseOfTheSteps) {
    const auto spec = linear_spec();
    EXPECT_EQ(spec.id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(spec.price_precision(), 2);
    EXPECT_EQ(spec.size_precision(), 3);
    EXPECT_EQ(spec.price_increment(), Price<>(10, 2));
    EXPECT_EQ(spec.min_quantity(), Quantity<>(1, 3));
    EXPECT_EQ(spec.max_quantity(), Quantity<>(1190000, 3));
    EXPECT_EQ(spec.min_notional(), Money<>(5, 0));
}

TEST(InstrumentSpec, RejectsStepsOfZeroOrBelow) {
    EXPECT_FALSE(InstrumentSpec::from(id("X.V"), Price<>(0, 2), Quantity<>(1, 3), Quantity<>(1, 3)));
    EXPECT_FALSE(InstrumentSpec::from(id("X.V"), Price<>(-1, 2), Quantity<>(1, 3), Quantity<>(1, 3)));
    EXPECT_FALSE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(0, 3), Quantity<>(1, 3)));
}

TEST(InstrumentSpec, LimitsKeepTheirOwnPrecision) {
    // Bybit's BTCUSDT spot: step 0.000001, but a maximum of 71.73956243.
    const auto spot = InstrumentSpec::from(id("BTCUSDT-SPOT.BYBIT"), Price<>(1, 2), Quantity<>(1, 6), Quantity<>(48, 6), Quantity<>(7173956243, 8));
    ASSERT_TRUE(spot);
    EXPECT_EQ(spot->max_quantity(), Quantity<>(7173956243, 8));
    EXPECT_EQ(spot->size_precision(), 6);

    // The minimum is compared with the maximum at the finer precision: 2.0 > 1.99.
    EXPECT_FALSE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(1, 1), Quantity<>(20, 1), Quantity<>(199, 2)));
    EXPECT_TRUE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(1, 1), Quantity<>(20, 1), Quantity<>(200, 2)));
    EXPECT_TRUE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(1, 1), Quantity<>(20, 1))); // no maximum
}

TEST(InstrumentSpec, EqualOnlyAtTheSamePrecisions) {
    // A tick of 0.10 is 0.1 in value, but makes prices of another precision: another spec.
    const auto spec = linear_spec();
    EXPECT_EQ(spec, linear_spec());
    EXPECT_NE(spec, *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1190000, 3), Money<>(5, 0)));
    // So are the limits, which keep the venue's precision.
    EXPECT_NE(spec, *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1190, 0), Money<>(5, 0)));
    EXPECT_NE(spec, *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1190000, 3), Money<>(500, 2)));
    EXPECT_NE(spec, *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1190000, 3)));
}

TEST(InstrumentSpec, AMarketOrderMayHaveALowerMaximumOfItsOwn) {
    // Bybit's BTCUSDT perpetual: 1500 BTC on a limit order, 150 on a market one.
    const auto spec = InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(1500000, 3), Money<>(5, 0),
                                           Quantity<>(150000, 3));
    ASSERT_TRUE(spec);
    EXPECT_EQ(spec->max_quantity(), Quantity<>(1500000, 3));
    EXPECT_EQ(spec->max_market_quantity(), Quantity<>(150000, 3));
    EXPECT_FALSE(linear_spec().max_market_quantity()) << "none unless the venue sets one";

    // Held to the minimum as the other maximum is.
    EXPECT_FALSE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(1, 1), Quantity<>(20, 1), std::nullopt, std::nullopt, Quantity<>(199, 2)));
    EXPECT_TRUE(InstrumentSpec::from(id("X.V"), Price<>(1, 2), Quantity<>(1, 1), Quantity<>(20, 1), std::nullopt, std::nullopt, Quantity<>(200, 2)));
}

TEST(InstrumentSpec, MakePriceRescalesExactly) {
    const auto spec = linear_spec(); // prices at precision 2
    EXPECT_EQ(spec.make_price(Price<>(166495, 1)), Price<>(1664950, 2)); // "16649.5": finer, exact
    EXPECT_EQ(spec.make_price(Price<>(16677, 0)), Price<>(1667700, 2));  // "16677"
    EXPECT_EQ(spec.make_price(Price<>(16649500, 3)), Price<>(1664950, 2)); // "16649.500": trailing zero
    EXPECT_FALSE(spec.make_price(Price<>(16649505, 3)));                  // "16649.505" would round
    EXPECT_EQ(spec.make_price(Price<>(-5, 1)), Price<>(-50, 2));           // spreads go below zero
}

TEST(InstrumentSpec, MakeQuantityRescalesExactly) {
    const auto spec = linear_spec(); // sizes at precision 3
    EXPECT_EQ(spec.make_quantity(Quantity<>(6, 3)), Quantity<>(6, 3));
    EXPECT_EQ(spec.make_quantity(Quantity<>(0, 0)), Quantity<>(0, 3)); // "0": a level removed
    EXPECT_FALSE(spec.make_quantity(Quantity<>(1, 4)));
    EXPECT_FALSE(spec.make_quantity(Quantity<>(UINT64_MAX, 0))); // overflows at precision 3
}

TEST(CurrencyPair, IsTwoDifferentCurrencies) {
    const auto pair = CurrencyPair::from(linear_spec("BTCUSDT-SPOT.BYBIT"), BTC, USDT);
    ASSERT_TRUE(pair);
    EXPECT_EQ(pair->base_currency(), BTC);
    EXPECT_EQ(pair->quote_currency(), USDT);
    EXPECT_FALSE(CurrencyPair::from(linear_spec("X.V"), BTC, BTC));
}

TEST(Instrument, QuoteCurrencyOfAnyKind) {
    const scoof::Instrument pair = *CurrencyPair::from(linear_spec("BTCUSDT-SPOT.BYBIT"), BTC, USDT);
    const scoof::Instrument perpetual = *CryptoPerpetual::from(linear_spec("BTCUSD-LINEAR.BYBIT"), BTC, USD, USD);
    EXPECT_EQ(scoof::quote_currency_of(pair), USDT);
    EXPECT_EQ(scoof::quote_currency_of(perpetual), USD);
}

TEST(Instrument, ContractSizeOfAContractOnly) {
    const scoof::Instrument pair = *CurrencyPair::from(linear_spec("BTCUSDT-SPOT.BYBIT"), BTC, USDT);
    const scoof::Instrument perpetual = *CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, Quantity<>(1, 2));
    const scoof::Instrument future = *CryptoFuture::from(linear_spec("BTCUSDT-250328.OKX"), BTC, USDT, USDT, 1000ms, 2000ms);
    EXPECT_EQ(scoof::contract_size_of(pair), std::nullopt);
    EXPECT_EQ(scoof::contract_size_of(perpetual), Quantity<>(1, 2));
    EXPECT_EQ(scoof::contract_size_of(future), Quantity<>(1, 0));
}

TEST(CryptoPerpetual, SettlesInTheQuoteCurrency) {
    const auto linear = CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT);
    ASSERT_TRUE(linear);
    EXPECT_EQ(linear->settlement_currency(), USDT);

    // Inverse, settled in the base currency, is not modelled.
    EXPECT_FALSE(CryptoPerpetual::from(linear_spec("BTCUSD-INVERSE.BYBIT"), BTC, USD, BTC));
    EXPECT_FALSE(CryptoPerpetual::from(linear_spec(), BTC, USDT, USD)); // settled in neither
    EXPECT_FALSE(CryptoPerpetual::from(linear_spec(), BTC, BTC, BTC));
}

TEST(CryptoPerpetual, HasAContractSizeAboveZero) {
    // As a venue that sizes in the base currency: one contract is one BTC.
    EXPECT_EQ(CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT)->contract_size(), Quantity<>(1, 0));
    // As OKX's BTC-USDT-SWAP: 0.01 BTC a contract.
    const auto okx = CryptoPerpetual::from(linear_spec("BTC-USDT-SWAP.OKX"), BTC, USDT, USDT, Quantity<>(1, 2));
    ASSERT_TRUE(okx);
    EXPECT_EQ(okx->contract_size(), Quantity<>(1, 2));
    EXPECT_FALSE(CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, Quantity<>(0, 2)));
}

TEST(CryptoFuture, ExpiresAfterItStarts) {
    const auto future = CryptoFuture::from(linear_spec("BTCUSDT-28MAR25.BYBIT"), BTC, USDT, USDT, 1724227200000ms, 1743148800000ms);
    ASSERT_TRUE(future);
    EXPECT_EQ(future->activation(), 1724227200000ms);
    EXPECT_EQ(future->expiration(), 1743148800000ms);
    EXPECT_FALSE(CryptoFuture::from(linear_spec(), BTC, USDT, USDT, 1000ms, 1000ms));
    EXPECT_FALSE(CryptoFuture::from(linear_spec(), BTC, USD, BTC, 1000ms, 2000ms)); // inverse
    EXPECT_FALSE(CryptoFuture::from(linear_spec(), BTC, USDT, USDT, 1000ms, 2000ms, Quantity<>(0, 0)));
}

TEST(Instruments, FindsByIdAndByKind) {
    Instruments instruments;
    instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT));
    instruments.add(*CurrencyPair::from(linear_spec("BTCUSDT-SPOT.BYBIT"), BTC, USDT));
    EXPECT_EQ(instruments.size(), 2u);

    const scoof::Instrument* found = instruments.find("BTCUSDT-LINEAR.BYBIT");
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(scoof::spec_of(*found).price_precision(), 2);
    EXPECT_NE(instruments.find(id("BTCUSDT-SPOT.BYBIT")), nullptr);
    EXPECT_EQ(instruments.find("ETHUSDT-LINEAR.BYBIT"), nullptr);

    EXPECT_NE(instruments.find_as<CryptoPerpetual>("BTCUSDT-LINEAR.BYBIT"), nullptr);
    EXPECT_EQ(instruments.find_as<CurrencyPair>("BTCUSDT-LINEAR.BYBIT"), nullptr); // another kind
    EXPECT_NE(instruments.find_as<CurrencyPair>(id("BTCUSDT-SPOT.BYBIT")), nullptr);
}

TEST(Instruments, AddReplacesInPlace) {
    Instruments instruments;
    const scoof::Instrument& stored = instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT));

    // The venue raises the maximum order size.
    const auto raised = *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(2000000, 3));
    const scoof::Instrument& replaced = instruments.add(*CryptoPerpetual::from(raised, BTC, USDT, USDT));

    EXPECT_EQ(&replaced, &stored);
    EXPECT_EQ(instruments.size(), 1u);
    EXPECT_EQ(scoof::spec_of(stored).max_quantity(), Quantity<>(2000000, 3));
}

TEST(Instruments, ReferencesStayValidAsOthersAreAdded) {
    Instruments instruments;
    const scoof::Instrument& first = instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT));
    for (int i = 0; i < 1000; ++i) {
        const std::string value = "S" + std::to_string(i) + "-LINEAR.BYBIT";
        instruments.add(*CryptoPerpetual::from(linear_spec(value.c_str()), BTC, USDT, USDT));
    }
    EXPECT_EQ(instruments.size(), 1001u);
    EXPECT_EQ(&first, instruments.find("BTCUSDT-LINEAR.BYBIT"));
    EXPECT_EQ(scoof::spec_of(first).id().value(), "BTCUSDT-LINEAR.BYBIT");

    std::size_t counted = 0;
    for (const scoof::Instrument& instrument: instruments.all()) {
        counted += scoof::spec_of(instrument).price_precision() == 2 ? 1 : 0;
    }
    EXPECT_EQ(counted, 1001u);
}

TEST(Currencies, FindsBySymbolAndReplacesInPlace) {
    Currencies currencies;
    const Currency& usdt = currencies.add(USDT);
    currencies.add(BTC);
    EXPECT_EQ(currencies.size(), 2u);

    ASSERT_NE(currencies.find("USDT"), nullptr);
    EXPECT_EQ(currencies.find("USDT")->precision(), 2);
    EXPECT_EQ(currencies.find("ETH"), nullptr);

    // A more precise listing of the same currency replaces the first.
    const Currency& replaced = currencies.add(*Currency::from(8, "USDT"));
    EXPECT_EQ(&replaced, &usdt);
    EXPECT_EQ(usdt.precision(), 8);
    EXPECT_EQ(currencies.size(), 2u);
}
