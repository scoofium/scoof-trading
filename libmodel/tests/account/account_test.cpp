// Tests for AccountBalance and the Currency it is kept in.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "model/account/AccountBalance.h"
#include "model/domain/Currency.h"
#include "model/domain/Money.h"
#include "tools/decimal/DynamicPrecision.h"

namespace {
    using scoof::AccountBalance;
    using scoof::Currency;
    using scoof::Money;

    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();

    constexpr Currency USDT = *Currency::from(2, "USDT");
    constexpr Currency BTC = *Currency::from(8, "BTC");

    constexpr Money<> usdt(const std::int64_t raw) {
        return Money<>(raw, 2);
    }
}

static_assert(sizeof(scoof::Currency) == 24);
static_assert(sizeof(AccountBalance) == 40);
static_assert(AccountBalance::from_total_locked(USDT, usdt(1000), usdt(250))->free() == usdt(750));

TEST(Currency, KeepsItsSymbolAndPrecision) {
    EXPECT_EQ(USDT.symbol(), "USDT");
    EXPECT_EQ(USDT.precision(), 2);
    EXPECT_EQ(USDT, *Currency::from(2, "USDT"));
    EXPECT_NE(USDT, BTC);
    EXPECT_NE(USDT, *Currency::from(6, "USDT")); // same symbol, other precision
}

TEST(Currency, RejectsInvalidSymbolsAndPrecisions) {
    EXPECT_FALSE(Currency::from(2, "").has_value());
    EXPECT_FALSE(Currency::from(2, std::string_view("ABCDEFGHIJKLMNOPQRSTUVW")).has_value()); // 23 characters
    EXPECT_TRUE(Currency::from(2, std::string_view("ABCDEFGHIJKLMNOPQRSTUV")).has_value());   // 22
    EXPECT_FALSE(Currency::from(scoof::DYNAMIC_PRECISION, "USDT").has_value());
}

TEST(AccountBalance, FromTotalAndLocked) {
    const auto balance = AccountBalance::from_total_locked(USDT, usdt(100000), usdt(25050));
    ASSERT_TRUE(balance.has_value());
    EXPECT_EQ(balance->currency(), USDT);
    EXPECT_EQ(balance->total(), usdt(100000));
    EXPECT_EQ(balance->locked(), usdt(25050));
    EXPECT_EQ(balance->free(), usdt(74950));
}

TEST(AccountBalance, FromFreeAndLocked) {
    const auto balance = AccountBalance::from_free_locked(BTC, Money<>(150000, 8), Money<>(50000, 8));
    ASSERT_TRUE(balance.has_value());
    EXPECT_EQ(balance->total(), Money<>(200000, 8));
    EXPECT_EQ(balance->locked(), Money<>(50000, 8));
    EXPECT_EQ(balance->free(), Money<>(150000, 8));
    // Both ways to the same balance.
    EXPECT_EQ(balance, AccountBalance::from_total_locked(BTC, Money<>(200000, 8), Money<>(50000, 8)));
}

TEST(AccountBalance, AmountsParsedFromAVenue) {
    // As a venue sends them: strings at the currency's precision.
    const auto free = Money<>::from("1234.56", USDT.precision());
    const auto locked = Money<>::from("100.00", USDT.precision());
    ASSERT_TRUE(free && locked);
    EXPECT_EQ(AccountBalance::from_free_locked(USDT, *free, *locked)->total(), usdt(133456));
}

TEST(AccountBalance, FreeAndTotalMayGoBelowZero) {
    // A margin account that owes more than it holds.
    const auto owing = AccountBalance::from_total_locked(USDT, usdt(100), usdt(300));
    ASSERT_TRUE(owing.has_value());
    EXPECT_EQ(owing->free(), usdt(-200));
    EXPECT_EQ(AccountBalance::from_free_locked(USDT, usdt(-500), usdt(200))->total(), usdt(-300));
    EXPECT_EQ(AccountBalance::from_total_locked(USDT, usdt(0), usdt(0))->free(), usdt(0));
}

TEST(AccountBalance, RejectsNegativeLocked) {
    EXPECT_FALSE(AccountBalance::from_total_locked(USDT, usdt(100), usdt(-1)).has_value());
    EXPECT_FALSE(AccountBalance::from_free_locked(USDT, usdt(100), usdt(-1)).has_value());
}

TEST(AccountBalance, RejectsAmountsAtAnotherPrecision) {
    EXPECT_FALSE(AccountBalance::from_total_locked(USDT, Money<>(100, 3), usdt(0)).has_value());
    EXPECT_FALSE(AccountBalance::from_total_locked(USDT, usdt(100), Money<>(0, 3)).has_value());
    EXPECT_FALSE(AccountBalance::from_free_locked(BTC, usdt(100), usdt(0)).has_value());
}

TEST(AccountBalance, RejectsAmountsWhoseSumOrDifferenceOverflows) {
    // free = total - locked, or total = free + locked, out of range.
    EXPECT_FALSE(AccountBalance::from_total_locked(USDT, usdt(MIN_SIGNED), usdt(1)).has_value());
    EXPECT_FALSE(AccountBalance::from_free_locked(USDT, usdt(MAX_SIGNED), usdt(1)).has_value());
    // The edges themselves fit.
    EXPECT_EQ(AccountBalance::from_total_locked(USDT, usdt(MAX_SIGNED), usdt(MAX_SIGNED))->free(), usdt(0));
    EXPECT_EQ(AccountBalance::from_free_locked(USDT, usdt(MAX_SIGNED - 1), usdt(1))->total(), usdt(MAX_SIGNED));
}

TEST(AccountBalance, ComparesByCurrencyAndAmounts) {
    const auto a = AccountBalance::from_total_locked(USDT, usdt(1000), usdt(100));
    EXPECT_EQ(a, AccountBalance::from_total_locked(USDT, usdt(1000), usdt(100)));
    EXPECT_NE(a, AccountBalance::from_total_locked(USDT, usdt(1000), usdt(200)));
    EXPECT_NE(a, AccountBalance::from_total_locked(*Currency::from(2, "USDC"), usdt(1000), usdt(100)));
}
