#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <arrow/array.h>

namespace scoof::store::details {
    // The value at `row` of `values`, an array of decimals of any width, as digits with a
    // point, as many after it as its scale, as Fixed parses: never with an exponent, which
    // Arrow's own formatting uses for small values ("-2.5E-7" for -0.00000025). Written to
    // `out`, which the view is of; nothing if `values` is of no decimal type.
    [[nodiscard]]
    std::optional<std::string_view> plain_decimal(const arrow::Array& values, std::int64_t row, std::string& out);
}
