#pragma once

#include "decimal/FixedValue.h"
#include "str/CString.h"
#include <optional>
#include <string_view>

namespace scoof {
    class Currency final {
    public:
        static constexpr std::uint8_t MAX_SYM_LEN = 22; 

        [[nodiscard]]
        FixedPrecision precision() const noexcept {
            return _precision;
        }

        [[nodiscard]]
        static constexpr std::optional<Currency> from(FixedPrecision precision, std::string_view symbol) noexcept {
            if (symbol.size() > MAX_SYM_LEN) {
                return std::nullopt;
            }

            return Currency(precision, symbol);
        }

    private:
        [[nodiscard]]
        explicit constexpr Currency(FixedPrecision precision, std::string_view symbol) noexcept:
            _precision(precision),
            _symbol(CString<MAX_SYM_LEN>::from_unchecked(symbol)) {}

        FixedPrecision _precision;
        CString<MAX_SYM_LEN> _symbol;
    };
}