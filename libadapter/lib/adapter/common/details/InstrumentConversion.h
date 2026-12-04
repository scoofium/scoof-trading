#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string_view>

#include "adapter/common/details/SkipReason.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instrument.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::adapter::details {
    // The precision given to a currency first met in an instrument list, which does not say;
    // enough for every amount the venues send.
    inline constexpr FixedPrecision DEFAULT_CURRENCY_PRECISION = 8;

    // Adds those of `symbols` that `currencies` does not know, at DEFAULT_CURRENCY_PRECISION;
    // empty ones are none. False if one is too long for a Currency.
    [[nodiscard]]
    inline bool add_currencies(Currencies& currencies, const std::span<const std::string_view> symbols) {
        bool known = true;
        for (const std::string_view symbol: symbols) {
            if (symbol.empty() || currencies.find(symbol) != nullptr) {
                continue;
            }
            if (const auto currency = Currency::from(DEFAULT_CURRENCY_PRECISION, symbol)) {
                currencies.add(*currency);
            } else {
                known = false;
            }
        }
        return known;
    }

    // The result of a kind's from(), which is optional, as an Instrument.
    template<typename Kind>
    [[nodiscard]]
    std::expected<Instrument, SkipReason> made(const std::optional<Kind>& kind) {
        if (!kind) {
            return std::unexpected(SkipReason::invalid);
        }
        return Instrument(*kind);
    }
}
