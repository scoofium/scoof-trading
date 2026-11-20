#pragma once

#include <string>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/common/instrument/InstrumentLoadErrc.h"

namespace scoof::adapter::bybit {
    // Why a load stopped, at which category.
    struct InstrumentLoadError final {
        InstrumentLoadErrc errc = InstrumentLoadErrc::request_failed;
        scoof::bybit::Category category = scoof::bybit::Category::Linear;
        std::string detail; // for logging: the error, status or retMsg
    };
}
