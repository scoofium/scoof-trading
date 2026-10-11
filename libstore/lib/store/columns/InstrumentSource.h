#pragma once

#include <optional>
#include <string>

#include "model/domain/InstrumentId.h"

namespace scoof::store {
    // Where a file's rows say what instrument they are of: the id given here, for a file of one
    // instrument, as many are; else a column of instrument ids, such as "BTCUSDT.BYBIT", or of
    // symbols alone, such as "BTCUSDT", when the venue is given.
    struct InstrumentSource final {
        std::optional<InstrumentId> id;    // every row's, when set
        std::string column = "instrument_id";
        std::optional<std::string> venue;  // when set, the column holds symbols of this venue
    };
}
