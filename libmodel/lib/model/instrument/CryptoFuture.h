#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Currency.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // A dated future: delivered or settled at its expiration. Linear and inverse as for
    // CryptoPerpetual.
    class CryptoFuture final {
    public:
        // Nothing when the base and quote currencies are the same, the settlement currency is
        // neither of them, or the future expires before it starts trading.
        [[nodiscard]]
        static constexpr std::optional<CryptoFuture> from(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency, const bool inverse, const std::chrono::milliseconds activation, const std::chrono::milliseconds expiration) noexcept {
            if (base_currency.symbol() == quote_currency.symbol()) {
                return std::nullopt;
            }
            if (settlement_currency.symbol() != base_currency.symbol() && settlement_currency.symbol() != quote_currency.symbol()) {
                return std::nullopt;
            }
            if (expiration <= activation) {
                return std::nullopt;
            }
            return CryptoFuture(spec, base_currency, quote_currency, settlement_currency, inverse, activation, expiration);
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
        constexpr CryptoFuture(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency, const bool inverse, const std::chrono::milliseconds activation, const std::chrono::milliseconds expiration) noexcept:
            _spec(spec),
            _base_currency(base_currency),
            _quote_currency(quote_currency),
            _settlement_currency(settlement_currency),
            _inverse(inverse),
            _activation(activation),
            _expiration(expiration) {}

        InstrumentSpec _spec;
        Currency _base_currency;
        Currency _quote_currency;
        Currency _settlement_currency;
        bool _inverse;
        std::chrono::milliseconds _activation;
        std::chrono::milliseconds _expiration;
    };
}
