#pragma once

#include <string>

#include "sim/backtest/ResultsErrc.h"

namespace scoof::sim {
    // Why a backtest's results could not be written.
    struct ResultsError final {
        ResultsErrc errc = ResultsErrc::unwritable_file;
        std::string detail; // for the user: the path, and what went wrong with it
    };
}
