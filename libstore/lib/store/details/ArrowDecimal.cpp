#include "store/details/ArrowDecimal.h"

#include <cstddef>
#include <utility>

#include <arrow/type.h>
#include <arrow/util/decimal.h>

namespace scoof::store::details {
    namespace {
        template<typename Decimal, typename Array>
        std::string_view digits_of(const arrow::Array& values, const std::int64_t row, std::string& out) {
            const auto& array = static_cast<const Array&>(values);
            std::string digits = Decimal(array.GetValue(row)).ToIntegerString();
            const std::int32_t scale = static_cast<const arrow::DecimalType&>(*array.type()).scale();
            const bool negative = digits.starts_with('-');
            if (negative) {
                digits.erase(0, 1);
            }
            if (scale <= 0) {
                digits.append(static_cast<std::size_t>(-scale), '0');
            } else {
                const auto decimals = static_cast<std::size_t>(scale);
                if (digits.size() <= decimals) {
                    digits.insert(0, decimals - digits.size() + 1, '0');
                }
                digits.insert(digits.size() - decimals, 1, '.');
            }
            out = negative ? "-" + digits : std::move(digits);
            return out;
        }
    }

    std::optional<std::string_view> plain_decimal(const arrow::Array& values, const std::int64_t row, std::string& out) {
        switch (values.type_id()) {
            case arrow::Type::DECIMAL32:  return digits_of<arrow::Decimal32, arrow::Decimal32Array>(values, row, out);
            case arrow::Type::DECIMAL64:  return digits_of<arrow::Decimal64, arrow::Decimal64Array>(values, row, out);
            case arrow::Type::DECIMAL128: return digits_of<arrow::Decimal128, arrow::Decimal128Array>(values, row, out);
            case arrow::Type::DECIMAL256: return digits_of<arrow::Decimal256, arrow::Decimal256Array>(values, row, out);
            default:                      return std::nullopt;
        }
    }
}
