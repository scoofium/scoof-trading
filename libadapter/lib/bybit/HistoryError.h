#pragma once

#include <string>

#include "bybit/HistoryErrc.h"

namespace scoof::adapter::bybit {
    // Why a history request failed.
    struct HistoryError final {
        HistoryErrc errc = HistoryErrc::request_failed;
        std::string detail; // for logging: the error, status or retMsg
    };
}
