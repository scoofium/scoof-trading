#pragma once

#include <optional>

#include "model/domain/Currency.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // A perpetual swap: a future without expiry, kept near the underlying's price by funding.
    //
    // Linear contracts are quoted, margined and settled in the quote currency (BTC-USDT settled
    // in USDT), and their sizes are amounts of the base currency. Inverse ones are settled in
    // the base currency (BTC-USD settled in BTC), and their sizes are numbers of contracts worth
    // a fixed amount of the quote currency each.
    class CryptoPerpetual final {
    public:
        // Nothing when the base and quote currencies are the same, or the settlement currency
        // is neither of them.
        [[nodiscard]]
        static constexpr std::optional<CryptoPerpetual> from(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency, const bool inverse) noexcept {
            if (base_currency.symbol() == quote_currency.symbol()) {
                return std::nullopt;
            }
            if (settlement_currency.symbol() != base_currency.symbol() && settlement_currency.symbol() != quote_currency.symbol()) {
                return std::nullopt;
            }
            return CryptoPerpetual(spec, base_currency, quote_currency, settlement_currency, inverse);
        }

        [[nodiscard]]
        constexpr const InstrumentSpec& spec() const noexcept {
            return _spec;
        }

        // The underlying.
        [[nodiscard]]
        constexpr const Currency& base_currency() const noexcept {
            return _base_currency;
        }

        // What a price is in.
        [[nodiscard]]
        constexpr const Currency& quote_currency() const noexcept {
            return _quote_currency;
        }

        // What margin and profits are in.
        [[nodiscard]]
        constexpr const Currency& settlement_currency() const noexcept {
            return _settlement_currency;
        }

        [[nodiscard]]
        constexpr bool inverse() const noexcept {
            return _inverse;
        }

        friend constexpr bool operator==(const CryptoPerpetual&, const CryptoPerpetual&) noexcept = default;

    private:
        constexpr CryptoPerpetual(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency, const bool inverse) noexcept:
            _spec(spec),
            _base_currency(base_currency),
            _quote_currency(quote_currency),
            _settlement_currency(settlement_currency),
            _inverse(inverse) {}

        InstrumentSpec _spec;
        Currency _base_currency;
        Currency _quote_currency;
        Currency _settlement_currency;
        bool _inverse;
    };
}
