#pragma once

#include <string>

#include "adapter/common/instrument/InstrumentLoadErrc.h"

namespace scoof::adapter::binance {
    // Why a load of Binance's contracts stopped: its one list, of exchangeInfo.
    struct InstrumentLoadError final {
        InstrumentLoadErrc errc = InstrumentLoadErrc::request_failed;
        std::string detail; // for logging: the error, status or Binance's message
    };
}
