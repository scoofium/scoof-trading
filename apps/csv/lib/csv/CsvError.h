#pragma once

#include <string>

#include "csv/CsvErrc.h"

namespace scoof::csv {
    // Why scoof_csv cannot run as asked: the option, and what is wrong with its value.
    struct CsvError final {
        CsvErrc errc = CsvErrc::unknown_option;
        std::string detail; // for people
    };
}
