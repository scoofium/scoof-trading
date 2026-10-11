#pragma once

#include "domain/Currency.h"
#include "domain/Money.h"

namespace scoof::sim {
    // What an account starts with.
    struct Deposit final {
        Currency currency;
        Money<> amount;
    };
}
