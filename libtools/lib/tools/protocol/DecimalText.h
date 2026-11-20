#pragma once

#include "tools/decimal/DecimalText.h"
#include "tools/decimal/Fixed.h"

// The decimals of exchanges' messages, read as tools/decimal/DecimalText.h reads any: by the
// venues' parsers and request builders and by the Redis codec, under the names they have here.
namespace scoof::protocol {
    // A decimal as an exchange sends it, exact, at the precision it was written with.
    using Decimal = SignedFixed;

    using scoof::DECIMAL_DIGITS;
    using scoof::parse_decimal;
    using scoof::parse_decimal_rounded;
}
