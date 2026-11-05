#pragma once

#include <chrono>
#include <optional>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Rate.h"
#include "model/domain/Timestamp.h"

namespace scoof {
    // What a position paid or was paid at one funding time: `amount` in `currency`, the
    // instrument's settlement currency, above zero when received and below when paid.
    struct FundingPayment final {
        InstrumentId instrument_id;
        Currency currency;
        Money<> amount;
        // The rate charged, and the price the position was valued at; nothing when the venue
        // does not say, as OKX's bills do not.
        std::optional<Rate<>> rate;
        std::optional<Price<>> mark_price;
        VenueTime ts_venue{}; // when the venue charged it, which may differ a little from the funding time
        LocalTime ts_local{};
    };
}
