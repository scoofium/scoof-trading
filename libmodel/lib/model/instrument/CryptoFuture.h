#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Currency.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // A dated future: delivered or settled at its expiration. Linear only, and sized in the base
    // currency through its contract size, as a CryptoPerpetual is.
    class CryptoFuture final {
    public:
        // Nothing when the base and quote currencies are the same, the settlement currency is
        // not the quote currency, the future expires before it starts trading, or the contract
        // size is not above zero.
        [[nodiscard]]
        static constexpr std::optional<CryptoFuture> from(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency,
                                                          const std::chrono::milliseconds activation, const std::chrono::milliseconds expiration,
                                                          const Quantity<> contract_size = Quantity<>(1, 0)) noexcept {
            if (base_currency.symbol() == quote_currency.symbol()) {
                return std::nullopt;
            }
            if (settlement_currency.symbol() != quote_currency.symbol() || contract_size.raw() == 0) {
                return std::nullopt;
            }
            if (expiration <= activation) {
                return std::nullopt;
            }
            return CryptoFuture(spec, base_currency, quote_currency, settlement_currency, activation, expiration, contract_size);
        }

        [[nodiscard]]
        constexpr const InstrumentSpec& spec() const noexcept {
            return _spec;
        }

        // The underlying, and what a quantity is an amount of.
        [[nodiscard]]
        constexpr const Currency& base_currency() const noexcept {
            return _base_currency;
        }

        // What a price is in.
        [[nodiscard]]
        constexpr const Currency& quote_currency() const noexcept {
            return _quote_currency;
        }

        // What margin and profits are in: the quote currency.
        [[nodiscard]]
        constexpr const Currency& settlement_currency() const noexcept {
            return _settlement_currency;
        }

        // What one of the venue's contracts is of the base currency, as for a CryptoPerpetual.
        [[nodiscard]]
        constexpr Quantity<> contract_size() const noexcept {
            return _contract_size;
        }

        // When it started trading, in milliseconds since the Unix epoch.
        [[nodiscard]]
        constexpr std::chrono::milliseconds activation() const noexcept {
            return _activation;
        }

        // When it expires, in milliseconds since the Unix epoch.
        [[nodiscard]]
        constexpr std::chrono::milliseconds expiration() const noexcept {
            return _expiration;
        }

        friend constexpr bool operator==(const CryptoFuture&, const CryptoFuture&) noexcept = default;

    private:
        constexpr CryptoFuture(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency,
                               const std::chrono::milliseconds activation, const std::chrono::milliseconds expiration, const Quantity<> contract_size) noexcept:
            _spec(spec),
            _base_currency(base_currency),
            _quote_currency(quote_currency),
            _settlement_currency(settlement_currency),
            _contract_size(contract_size),
            _activation(activation),
            _expiration(expiration) {}

        InstrumentSpec _spec;
        Currency _base_currency;
        Currency _quote_currency;
        Currency _settlement_currency;
        Quantity<> _contract_size;
        std::chrono::milliseconds _activation;
        std::chrono::milliseconds _expiration;
    };
}
