#pragma once

#include <variant>

#include "model/domain/Currency.h"

#include "model/instrument/CryptoFuture.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/InstrumentSpec.h"

namespace scoof {
    // Any instrument; each kind holds an InstrumentSpec, see spec_of().
    using Instrument = std::variant<CurrencyPair, CryptoPerpetual, CryptoFuture>;

    // What every kind of instrument has.
    [[nodiscard]]
    constexpr const InstrumentSpec& spec_of(const Instrument& instrument) noexcept {
        return std::visit([](const auto& kind) -> const InstrumentSpec& { return kind.spec(); }, instrument);
    }

    // The currency its prices are in, which every kind has too.
    [[nodiscard]]
    constexpr const Currency& quote_currency_of(const Instrument& instrument) noexcept {
        return std::visit([](const auto& kind) -> const Currency& { return kind.quote_currency(); }, instrument);
    }
}
