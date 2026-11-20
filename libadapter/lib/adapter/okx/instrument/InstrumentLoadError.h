#pragma once

#include <string>

#include "adapter/common/instrument/InstrumentLoadErrc.h"
#include "adapter/okx/protocol/enums/InstType.h"

namespace scoof::adapter::okx {
    // Why a load stopped, at which instrument type.
    struct InstrumentLoadError final {
        InstrumentLoadErrc errc = InstrumentLoadErrc::request_failed;
        scoof::okx::InstType inst_type = scoof::okx::InstType::Spot;
        std::string detail; // for logging: the error, status or msg
    };
}
