#pragma once

#include <expected>
#include <functional>
#include <span>
#include <string_view>

#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "scoof/backtest_robot/InstrumentsError.h"

namespace scoof::robot {
    // A venue whose instruments a backtest can take from its saved responses: what reads them
    // as the venue's own loader does live, so that a backtest trades the instrument the live
    // robot would. The program gives the venues it knows; the backtest itself knows none.
    struct BacktestVenue final {
        std::string_view venue; // of its instruments' ids, as "BYBIT" of "BTCUSDT-LINEAR.BYBIT"
        // Reads `responses`, the bodies of the venue's instruments request saved earlier, for
        // the list `instrument` is in, into `instruments`; why not, if they are not that.
        std::function<std::expected<void, InstrumentsError>(const InstrumentId& instrument, std::span<const std::string_view> responses, Instruments& instruments)> read;
    };
}
