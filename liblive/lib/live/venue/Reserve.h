#pragma once

#include <string>

#include "model/domain/Money.h"

namespace scoof::live {
    // An amount of a currency of the account that is not the strategies': kept out of what the
    // balances say the pairs hold, so that a strategy neither takes it for its own position nor
    // closes it with that. See ExecutionEngine::set_reserve().
    struct Reserve final {
        std::string currency;
        Money<> amount;

        friend bool operator==(const Reserve&, const Reserve&) = default;
    };
}
