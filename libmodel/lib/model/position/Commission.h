#pragma once

#include "model/domain/Currency.h"
#include "model/domain/Money.h"

namespace scoof {
    // What a position has paid a venue in one currency; below zero for net rebates.
    struct Commission final {
        Currency currency;
        Money<> amount;

        friend constexpr bool operator==(const Commission&, const Commission&) noexcept = default;
    };
}
