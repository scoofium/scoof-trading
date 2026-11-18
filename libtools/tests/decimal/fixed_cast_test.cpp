// Tests for fixed_cast() and checked_fixed_cast(): a Fixed<> as another kind of Fixed<>.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <type_traits>

#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedCast.h"

namespace {
    using scoof::checked_fixed_cast;
    using scoof::Fixed;
    using scoof::fixed_cast;
    using scoof::SignedFixed;

    struct PriceTag;
    struct AmountTag;
    using Price = Fixed<scoof::DYNAMIC_PRECISION, scoof::SignedFixedValue, PriceTag>;
    using Amount = Fixed<scoof::DYNAMIC_PRECISION, scoof::FixedValue, AmountTag>;

    constexpr std::uint64_t MAX_RAW = std::numeric_limits<std::uint64_t>::max();
    constexpr std::int64_t MAX_SIGNED = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t MIN_SIGNED = std::numeric_limits<std::int64_t>::min();

    // fixed_cast() is offered only where it always holds: of one raw type.
    template<typename To, typename From>
    concept Castable = requires(From value) { fixed_cast<To>(value); };
}

static_assert(Castable<Price, SignedFixed<>>);
static_assert(Castable<SignedFixed<>, Price>);
static_assert(!Castable<Amount, SignedFixed<>>);
static_assert(!Castable<SignedFixed<>, Amount>);
static_assert(std::is_same_v<decltype(fixed_cast<Price>(SignedFixed<>(1, 2))), Price>);
static_assert(fixed_cast<Price>(SignedFixed<>(-125, 2)).raw() == -125);

TEST(FixedCast, KeepsTheNumberAndThePrecision) {
    const auto price = fixed_cast<Price>(SignedFixed<>(-12345, 2));
    EXPECT_EQ(price.raw(), -12345);
    EXPECT_EQ(price.precision(), 2);
    EXPECT_TRUE(scoof::identical(fixed_cast<SignedFixed<>>(price), SignedFixed<>(-12345, 2)));
}

TEST(CheckedFixedCast, HoldsWhatTheRawTypeCan) {
    EXPECT_TRUE(scoof::identical(*checked_fixed_cast<Amount>(SignedFixed<>(150, 3)), Amount(150, 3)));
    EXPECT_TRUE(scoof::identical(*checked_fixed_cast<Amount>(SignedFixed<>(MAX_SIGNED, 0)), Amount(static_cast<std::uint64_t>(MAX_SIGNED), 0)));
    EXPECT_TRUE(scoof::identical(*checked_fixed_cast<SignedFixed<>>(Amount(static_cast<std::uint64_t>(MAX_SIGNED), 8)), SignedFixed<>(MAX_SIGNED, 8)));
    // Of one raw type, it always holds, as fixed_cast().
    EXPECT_TRUE(scoof::identical(*checked_fixed_cast<Price>(SignedFixed<>(MIN_SIGNED, 1)), Price(MIN_SIGNED, 1)));
}

TEST(CheckedFixedCast, NothingBeyondIt) {
    // Below zero for an unsigned raw, which a static_cast would wrap to a huge amount.
    EXPECT_FALSE(checked_fixed_cast<Amount>(SignedFixed<>(-1, 2)).has_value());
    EXPECT_FALSE(checked_fixed_cast<Amount>(SignedFixed<>(MIN_SIGNED, 0)).has_value());
    // Past the signed maximum, which a static_cast would wrap below zero.
    EXPECT_FALSE(checked_fixed_cast<SignedFixed<>>(Amount(static_cast<std::uint64_t>(MAX_SIGNED) + 1, 0)).has_value());
    EXPECT_FALSE(checked_fixed_cast<Price>(Amount(MAX_RAW, 4)).has_value());
}
