#pragma once

#include <cstddef>
#include <expected>
#include <format>

#include "store/StoreError.h"
#include "store/columns/TradeColumns.h"
#include "store/details/ParquetRows.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store::details {
    // The current row's value in `column` as an F, a Fixed<> such as Price or Quantity, at
    // `precision`.
    template<typename F>
    [[nodiscard]]
    std::expected<F, StoreError> fixed_at(const ParquetRows& rows, const std::size_t column, const FixedPrecision precision) {
        const auto text = rows.decimal_text(column);
        if (!text) {
            return std::unexpected(text.error());
        }
        const auto value = F::from(*text, precision);
        if (!value) {
            return std::unexpected(rows.error_at(column, StoreErrc::invalid_value, std::format("{} does not fit at precision {}", *text, precision)));
        }
        return *value;
    }
}
