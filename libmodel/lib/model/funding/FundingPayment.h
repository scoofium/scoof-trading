#pragma once

#include <chrono>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Rate.h"

namespace scoof {
    // What a position paid or was paid at one funding time: `amount` in `currency`, the
    // instrument's settlement currency, above zero when received and below when paid.
    struct FundingPayment final {
        InstrumentId instrument_id;
        Currency currency;
        Money<> amount;
        Rate<> rate;        // the rate charged
        Price<> mark_price; // the price the position was valued at
        std::chrono::milliseconds ts_event{}; // the funding time
        std::chrono::milliseconds ts_init{};
    };
}
