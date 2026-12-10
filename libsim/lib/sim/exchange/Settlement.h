#pragma once

#include <variant>

#include "model/domain/Currency.h"
#include "model/instrument/Instrument.h"

namespace scoof::sim {
    // The currency a fill on `instrument` settles in, and so what an account trading it holds:
    // a derivative's settlement currency, a pair's quote currency.
    [[nodiscard]]
    inline const Currency& settlement_of(const Instrument& instrument) {
        return std::visit([](const auto& kind) -> const Currency& {
            if constexpr (requires { kind.settlement_currency(); }) {
                return kind.settlement_currency();
            } else {
                return kind.quote_currency();
            }
        }, instrument);
    }
}
