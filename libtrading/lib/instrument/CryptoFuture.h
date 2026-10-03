#pragma once

#include "domain/Currency.h"
#include "decimal/Fixed.h"
#include "decimal/FixedRaw.h"

namespace scoof {
    class CryptoFuture final {
    public:
        explicit CryptoFuture(Currency underlying, Currency quote_currency, FixedPrecision price_precision, Fixed size_increment) noexcept:
            _underlying(underlying),
            _quote_currency(quote_currency),
            _price_precision(price_precision),
            _size_increment(size_increment) {}

        [[nodiscard]]
        const Currency& underlying() const noexcept {
            return _underlying;
        }

        [[nodiscard]]
        const Currency& quote_currency() const noexcept {
            return _quote_currency;
        }

        [[nodiscard]]
        FixedPrecision price_precision() const noexcept {
            return _price_precision;
        }

        [[nodiscard]]
        Fixed size_increment() const noexcept {
            return _size_increment;
        }

    private:
        Currency _underlying;
        Currency _quote_currency;
        FixedPrecision _price_precision;
        Fixed _size_increment;
    };
}