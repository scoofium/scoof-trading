#pragma once

#include "model/domain/Currency.h"
#include "model/domain/Money.h"

namespace scoof {
    // The most the realized profit, less commissions, in `currency` may fall to below zero
    // before the risk engine stops trading from adding to positions.
    struct LossLimit final {
        Currency currency;
        Money<> max_loss;
    };
}
