#include "Rsi.h"

#include <ta_func.h>
#include "utils/Error.h"

namespace core::indicator {
    double Rsi::eval(const std::span<double const> dataframe) const noexcept {
        assertion(dataframe.size() < 4096, "should be");
        TA_Real    out[4096];
        TA_Integer outBeg;
        TA_Integer outNbElement;

        const auto size = static_cast<int>(dataframe.size())-1;
        const auto retCode = TA_RSI(0, size, dataframe.data(), m_opt_time_period, &outBeg, &outNbElement, &out[0]);
        assertion(retCode == TA_SUCCESS, "something is going wrong");
        return out[outNbElement-1];
    }
}
