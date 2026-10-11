#pragma once

#include <cstdint>

namespace scoof::robot {
    // Why a backtest has no instrument to trade.
    enum class InstrumentsErrc: std::uint8_t {
        invalid_currency,   // a currency that is none, or a base currency that cannot be told
        invalid_precision,  // precisions an instrument cannot have
        invalid_instrument, // an id that is none of the venue's, or one no instrument can be made of
        unknown_venue,      // a venue whose saved instruments the program cannot read
        unreadable_file,    // a file of saved instruments that cannot be read
        invalid_response,   // what was saved is not the venue's instrument list
        not_listed,         // the instrument is not among those saved
    };
}
