#pragma once

#include <variant>

#include "model/domain/Currency.h"
#include "model/instrument/Instrument.h"
#include "tools/Overloaded.h"

namespace scoof::sim {
    // The currency a fill on `instrument` settles in, and so what an account trading it holds:
    // a derivative's settlement currency, a pair's quote currency.
    [[nodiscard]]
    inline const Currency& settlement_of(const Instrument& instrument) {
        return std::visit(Overloaded{
            [](const CurrencyPair& pair) -> const Currency& { return pair.quote_currency(); },
            [](const CryptoPerpetual& perpetual) -> const Currency& { return perpetual.settlement_currency(); },
        }, instrument);
    }
}
