#pragma once

#include <optional>

#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/instrument/InstrumentSpec.h"
#include "protocol/common/DecimalText.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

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

    [[nodiscard]]
    inline Rate<> to_rate(const Decimal value) noexcept {
        return Rate<>(value.raw(), value.precision());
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

    // `a` divided by `b`, exactly, at the least precision that holds it: 0.03 / 0.01 is 3, and
    // 0.5 / 4 is 0.125. Nothing when `b` is not above zero or `a` is below it, or the quotient
    // has no exact decimal, as 1 / 3, or does not fit.
    [[nodiscard]]
    inline std::optional<Decimal> quotient(const Decimal a, const Decimal b) noexcept {
        if (b.raw() <= 0 || a.raw() < 0) {
            return std::nullopt;
        }
        // a / b = (a.raw / b.raw) * 10^(b.precision - a.precision): the quotient at precision p
        // has the raw value a.raw * 10^(p + b.precision - a.precision) / b.raw.
        constexpr int MAX_PRECISION = 18; // what a 64-bit raw value always holds
        for (int p = 0; p <= MAX_PRECISION; ++p) {
            const int shift = p + b.precision() - a.precision();
            SignedFixedValue scaled = shift >= 0 ? a.raw() : b.raw();
            bool fits = true;
            for (int i = 0; i < (shift >= 0 ? shift : -shift) && fits; ++i) {
                fits = scoof::details::checked_mul(scaled, SignedFixedValue{10}, scaled);
            }
            if (shift >= 0) {
                if (!fits) {
                    return std::nullopt; // a finer precision only scales further
                }
                if (scaled % b.raw() == 0) {
                    return Decimal(scaled / b.raw(), static_cast<FixedPrecision>(p));
                }
            } else if (fits && a.raw() % scaled == 0) {
                return Decimal(a.raw() / scaled, static_cast<FixedPrecision>(p));
            }
        }
        return std::nullopt;
    }
}
