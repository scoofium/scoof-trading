#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

#include "decimal/FixedValue.h"
#include "domain/Currencies.h"
#include "instrument/Instrument.h"

namespace scoof::adapter::details {
    // Why an instrument a venue lists is not converted.
    enum class SkipReason: std::uint8_t {
        unsupported, // what the model has no type for yet, such as options
        closed,      // no longer trading
        invalid,     // limits or currencies the model rejects, e.g. a tick size of zero
    };

    // Why a venue's order, fill or position is not converted.
    enum class ExecutionSkip: std::uint8_t {
        not_a_trade, // an execution that pays funding, or settles or delivers a contract
        no_fill,     // an order update that reports no fill: none of it to convert to one
        unsupported, // what the model has no form for: options, hedge-mode positions, and spot
                     // market buys, which venues size in the quote currency
        invalid,     // values that do not fit the instrument, or ids that do not fit the model's
    };

    // The precision given to a currency first met in an instrument list, which does not say;
    // enough for every amount the venues send.
    inline constexpr FixedPrecision DEFAULT_CURRENCY_PRECISION = 8;

    // Adds those of `symbols` that `currencies` does not know, at DEFAULT_CURRENCY_PRECISION;
    // empty ones are none. False if one is too long for a Currency.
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
