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
    const scoof::Instrument inverse = *CryptoPerpetual::from(linear_spec("BTCUSD-INVERSE.BYBIT"), BTC, USD, BTC, true);
    EXPECT_EQ(scoof::quote_currency_of(pair), USDT);
    EXPECT_EQ(scoof::quote_currency_of(inverse), USD);
}

TEST(CryptoPerpetual, SettlesInTheBaseOrTheQuoteCurrency) {
    const auto linear = CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, false);
    ASSERT_TRUE(linear);
    EXPECT_FALSE(linear->inverse());
    EXPECT_EQ(linear->settlement_currency(), USDT);

    const auto inverse = CryptoPerpetual::from(linear_spec("BTCUSD-INVERSE.BYBIT"), BTC, USD, BTC, true);
    ASSERT_TRUE(inverse);
    EXPECT_TRUE(inverse->inverse());
    EXPECT_EQ(inverse->settlement_currency(), BTC);

    EXPECT_FALSE(CryptoPerpetual::from(linear_spec(), BTC, USDT, USD, false)); // settled in neither
    EXPECT_FALSE(CryptoPerpetual::from(linear_spec(), BTC, BTC, BTC, false));
}

TEST(CryptoFuture, ExpiresAfterItStarts) {
    const auto future = CryptoFuture::from(linear_spec("BTCUSDH25-INVERSE.BYBIT"), BTC, USD, BTC, true, 1724227200000ms, 1743148800000ms);
    ASSERT_TRUE(future);
    EXPECT_EQ(future->activation(), 1724227200000ms);
    EXPECT_EQ(future->expiration(), 1743148800000ms);
    EXPECT_FALSE(CryptoFuture::from(linear_spec(), BTC, USD, BTC, true, 1000ms, 1000ms));
    EXPECT_FALSE(CryptoFuture::from(linear_spec(), BTC, USD, USDT, true, 1000ms, 2000ms));
}

TEST(Instruments, FindsByIdAndByKind) {
    Instruments instruments;
    instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, false));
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
    const scoof::Instrument& stored = instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, false));

    // The venue raises the maximum order size.
    const auto raised = *InstrumentSpec::from(id("BTCUSDT-LINEAR.BYBIT"), Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3), Quantity<>(2000000, 3));
    const scoof::Instrument& replaced = instruments.add(*CryptoPerpetual::from(raised, BTC, USDT, USDT, false));

    EXPECT_EQ(&replaced, &stored);
    EXPECT_EQ(instruments.size(), 1u);
    EXPECT_EQ(scoof::spec_of(stored).max_quantity(), Quantity<>(2000000, 3));
}

TEST(Instruments, ReferencesStayValidAsOthersAreAdded) {
    Instruments instruments;
    const scoof::Instrument& first = instruments.add(*CryptoPerpetual::from(linear_spec(), BTC, USDT, USDT, false));
    for (int i = 0; i < 1000; ++i) {
        const std::string value = "S" + std::to_string(i) + "-LINEAR.BYBIT";
        instruments.add(*CryptoPerpetual::from(linear_spec(value.c_str()), BTC, USDT, USDT, false));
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
