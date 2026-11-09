#pragma once

#include <cstdint>

#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof {
    // `value` as a double, for what is not exact anyway and for what only shows it: statistics,
    // averages and the indicators made of them, and charts. Never to decide an order, a size or
    // a limit, nor to be made a price again: a double holds some 16 digits to a Fixed's 19, and
    // no decimal fraction but those of halves, quarters and so on exactly, so that 0.1 + 0.2 is
    // not 0.3. Prices, sizes and money are worked out as Fixed, exactly; this is where they
    // leave it, as Fixed::from() of a double is where a double comes in.
    //
    // It is the double nearest the value while its raw value is no more than 2^53 either side
    // of zero, as every price and size of a venue's is: one division of two doubles that are
    // each exact, 10 to a Fixed's precision being exact up to 10^22, which rounds once. A raw
    // value beyond is rounded to a double first, and so may be a unit of the last place off.
    //
    // A function of its own, in a header of its own, rather than a member of Fixed, so that
    // what works in Fixed is not offered a double at every value: what wants one includes this.
    template<std::uint8_t P, FixedRep Raw, typename Tag>
    [[nodiscard]]
    constexpr double to_double(const Fixed<P, Raw, Tag> value) noexcept {
        return static_cast<double>(value.raw()) / details::pow10(value.precision());
    }
}
