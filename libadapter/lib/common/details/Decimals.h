#pragma once

#include <optional>

#include "common/DecimalText.h"
#include "decimal/DynamicPrecision.h"
#include "decimal/FixedValue.h"
#include "decimal/details/MathUtils.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "instrument/InstrumentSpec.h"

namespace scoof::adapter::details {
    // A venue's decimals, as parsed, as the model's values: the raw values are the same, only the
    // types differ.
    using protocol::Decimal;

    [[nodiscard]]
    inline Price<> to_price(const Decimal value) noexcept {
        return Price<>(value.raw(), value.precision());
    }

    [[nodiscard]]
    inline Money<> to_money(const Decimal value) noexcept {
        return Money<>(value.raw(), value.precision());
    }

    // Nothing for a value below zero, which a quantity cannot be.
    [[nodiscard]]
    inline std::optional<Quantity<>> to_quantity(const Decimal value) noexcept {
        if (value.raw() < 0) {
            return std::nullopt;
        }
        return Quantity<>(static_cast<FixedValue>(value.raw()), value.precision());
    }

    // `value` at `spec`'s price precision; nothing if it is finer than the tick.
    [[nodiscard]]
    inline std::optional<Price<>> price(const InstrumentSpec& spec, const Decimal value) noexcept {
        return spec.make_price(to_price(value));
    }

    // `value` at `spec`'s size precision; nothing if it is below zero or finer than the step.
    [[nodiscard]]
    inline std::optional<Quantity<>> quantity(const InstrumentSpec& spec, const Decimal value) noexcept {
        const auto size = to_quantity(value);
        return size ? spec.make_quantity(*size) : std::nullopt;
    }

    // As the venue sends it, finer than the tick if it is: an average, or the venue's estimate.
    // Nothing for zero, which venues send for what does not apply.
    [[nodiscard]]
    inline std::optional<Price<>> exact_price(const std::optional<Decimal> value) noexcept {
        if (!value || value->raw() == 0) {
            return std::nullopt;
        }
        return to_price(*value);
    }

    [[nodiscard]]
    inline std::optional<Money<>> money(const std::optional<Decimal> value) noexcept {
        return value ? std::optional(to_money(*value)) : std::nullopt;
    }

    // `a` times `b`, exactly; nothing when it does not fit.
    [[nodiscard]]
    inline std::optional<Decimal> product(const Decimal a, const Decimal b) noexcept {
        SignedFixedValue raw = 0;
        const unsigned precision = a.precision() + b.precision();
        if (precision >= DYNAMIC_PRECISION || !scoof::details::checked_mul(a.raw(), b.raw(), raw)) {
            return std::nullopt;
        }
        return Decimal(raw, static_cast<FixedPrecision>(precision));
    }
}
