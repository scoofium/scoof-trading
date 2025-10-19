#pragma once

#include <ta_func.h>

#include "utils/Error.h"

namespace core::indicator {
    class TechAnalysis final {
    public:
        explicit TechAnalysis() noexcept {
            const auto retCode = TA_Initialize();
            assertion(retCode == TA_SUCCESS, "initialization error");
        }

        ~TechAnalysis() noexcept {
            const auto retCode = TA_Shutdown();
            assertion(retCode == TA_SUCCESS, "shutdown error");
        }
    };
}
