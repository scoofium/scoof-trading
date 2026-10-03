#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "decimal/DynamicPrecision.h"
#include "decimal/FixedValue.h"
#include "str/CString.h"

namespace scoof {
    // A currency or asset, e.g. USDT at precision 2: the symbol, and the precision its amounts
    // of Money are kept at.
    class Currency final {
    public:
        static constexpr std::uint8_t MAX_SYM_LEN = 22;

        [[nodiscard]]
        constexpr FixedPrecision precision() const noexcept {
            return _precision;
        }

        [[nodiscard]]
        constexpr std::string_view symbol() const noexcept {
            return _symbol.view();
        }

        // Nothing for an empty symbol, one longer than MAX_SYM_LEN, or the DYNAMIC_PRECISION
        // sentinel as the precision.
        [[nodiscard]]
        static constexpr std::optional<Currency> from(FixedPrecision precision, std::string_view symbol) noexcept {
            if (symbol.empty() || symbol.size() > MAX_SYM_LEN || precision == DYNAMIC_PRECISION) {
                return std::nullopt;
            }

            return Currency(precision, symbol);
        }

        friend constexpr bool operator==(const Currency&, const Currency&) noexcept = default;

    private:
        explicit constexpr Currency(FixedPrecision precision, std::string_view symbol) noexcept:
            _precision(precision),
            _symbol(CString<MAX_SYM_LEN>::from_unchecked(symbol)) {}

        FixedPrecision _precision;
        CString<MAX_SYM_LEN> _symbol;
    };
}