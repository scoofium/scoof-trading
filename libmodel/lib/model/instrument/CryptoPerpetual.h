#pragma once

#include <optional>

#include "model/domain/Currency.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // A perpetual swap: a future without expiry, kept near the underlying's price by funding.
    //
    // Linear only: quoted, margined and settled in the quote currency (BTC-USDT settled in
    // USDT), so that a price times a quantity is money in the quote currency, as it is for a
    // pair, and what positions, risk limits and a backtest work out holds for it. Inverse
    // contracts, settled in the base currency, are not modelled, and adapters skip them.
    //
    // Its sizes are amounts of the base currency, whatever the venue sizes its orders in. A
    // venue that sizes them in contracts, as OKX does, gives what one contract is of the base
    // currency as the contract size, by which its sizes are converted; one that sizes them in
    // the base currency, as Bybit does, has a contract size of 1.
    class CryptoPerpetual final {
    public:
        // Nothing when the base and quote currencies are the same, the settlement currency is
        // not the quote currency, or the contract size is not above zero.
        [[nodiscard]]
        static constexpr std::optional<CryptoPerpetual> from(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency,
                                                             const Quantity<> contract_size = Quantity<>(1, 0)) noexcept {
            if (base_currency.symbol() == quote_currency.symbol()) {
                return std::nullopt;
            }
            if (settlement_currency.symbol() != quote_currency.symbol() || contract_size.raw() == 0) {
                return std::nullopt;
            }
            return CryptoPerpetual(spec, base_currency, quote_currency, settlement_currency, contract_size);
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

        // What margin, profits and funding are in: the quote currency.
        [[nodiscard]]
        constexpr const Currency& settlement_currency() const noexcept {
            return _settlement_currency;
        }

        // What one of the venue's contracts is of the base currency: 1 where the venue sizes
        // in the base currency itself.
        [[nodiscard]]
        constexpr Quantity<> contract_size() const noexcept {
            return _contract_size;
        }

        friend constexpr bool operator==(const CryptoPerpetual&, const CryptoPerpetual&) noexcept = default;

    private:
        constexpr CryptoPerpetual(const InstrumentSpec& spec, const Currency& base_currency, const Currency& quote_currency, const Currency& settlement_currency,
                                  const Quantity<> contract_size) noexcept:
            _spec(spec),
            _base_currency(base_currency),
            _quote_currency(quote_currency),
            _settlement_currency(settlement_currency),
            _contract_size(contract_size) {}

        InstrumentSpec _spec;
        Currency _base_currency;
        Currency _quote_currency;
        Currency _settlement_currency;
        Quantity<> _contract_size;
    };
}
