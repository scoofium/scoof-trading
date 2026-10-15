#pragma once

#include <cstdint>
#include <string_view>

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

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const InstrumentsErrc errc) noexcept {
        switch (errc) {
            case InstrumentsErrc::invalid_currency:   return "invalid currency";
            case InstrumentsErrc::invalid_precision:  return "invalid precision";
            case InstrumentsErrc::invalid_instrument: return "invalid instrument";
            case InstrumentsErrc::unknown_venue:      return "unknown venue";
            case InstrumentsErrc::unreadable_file:    return "unreadable file";
            case InstrumentsErrc::invalid_response:   return "invalid response";
            case InstrumentsErrc::not_listed:         return "not listed";
        }
        return "?";
    }
}
