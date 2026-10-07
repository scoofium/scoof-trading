#pragma once

#include <string>

#include "common/HistoryErrc.h"

namespace scoof::adapter {
    // Why a history request failed.
    struct HistoryError final {
        HistoryErrc errc = HistoryErrc::request_failed;
        std::string detail; // for logging: the error, status or retMsg
    };
}
