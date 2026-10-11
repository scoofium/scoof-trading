#pragma once

#include <string>

#include "store/StoreErrc.h"

namespace scoof::store {
    // Why a reader could not open its file, or stopped before its end.
    struct StoreError final {
        StoreErrc errc = StoreErrc::open_failed;
        std::string detail; // what and where: the column, the row, Arrow's message
    };
}
