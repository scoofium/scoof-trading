#pragma once

#include <optional>

#include "model/domain/Currency.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // A spot market: one currency bought and sold for another, e.g. BTC for USDT.
    class CurrencyPair final {
    public:
        // Nothing when the two currencies are the same.
        [[nodiscard]]
        static constexpr std::optional<CurrencyPair> from(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency) noexcept {
            if (base_currency.symbol() == quote_currency.symbol()) {
                return std::nullopt;
            }
            return CurrencyPair(spec, base_currency, quote_currency);
        }

        [[nodiscard]]
        constexpr const InstrumentSpec& spec() const noexcept {
            return _spec;
        }

        // What a quantity is an amount of.
        [[nodiscard]]
        constexpr const Currency& base_currency() const noexcept {
            return _base_currency;
        }

        // What a price is in.
        [[nodiscard]]
        constexpr const Currency& quote_currency() const noexcept {
            return _quote_currency;
        }

        friend constexpr bool operator==(const CurrencyPair&, const CurrencyPair&) noexcept = default;

    private:
        constexpr CurrencyPair(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency) noexcept:
            _spec(spec),
            _base_currency(base_currency),
            _quote_currency(quote_currency) {}

        InstrumentSpec _spec;
        Currency _base_currency;
        Currency _quote_currency;
    };
}
