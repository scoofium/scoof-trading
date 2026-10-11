#pragma once

#include "model/domain/Currency.h"
#include "model/domain/Money.h"

namespace scoof::sim {
    // What an account starts with.
    struct Deposit final {
        Currency currency;
        Money<> amount;
    };
}
