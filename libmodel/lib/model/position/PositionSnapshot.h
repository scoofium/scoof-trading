#pragma once

#include <chrono>
#include <optional>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/position/PositionSide.h"

namespace scoof {
    // A position as the venue reports it, to seed a Position with at start, or to check one
    // against. The venue works its figures out its own way, so its prices may be finer than the
    // instrument's, and its profits differ from a Position's by what the venue counts in them.
    struct PositionSnapshot final {
        InstrumentId instrument_id;
        PositionSide side = PositionSide::Flat;
        Quantity<> quantity;                         // zero when flat
        std::optional<Price<>> entry_price{};        // the average, when open
        std::optional<Price<>> mark_price{};
        std::optional<Price<>> liquidation_price{};
        std::optional<Money<>> unrealized_pnl{};
        std::optional<Money<>> realized_pnl{};        // all the venue counts, since the position was first opened
        // When the venue last changed the position, if it says: not when it was opened. None for
        // a snapshot made here, as of a balance.
        std::optional<VenueTime> ts_venue{};
        LocalTime ts_local{};
    };
}
