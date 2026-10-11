#pragma once

namespace scoof::indicator {
    // The moving average convergence divergence: the fast EMA less the slow one, its signal
    // line, an EMA of it, and the histogram, the MACD less its signal.
    struct MacdValue final {
        double macd = 0.0;
        double signal = 0.0;
        double histogram = 0.0;

        friend constexpr bool operator==(const MacdValue&, const MacdValue&) noexcept = default;
    };
}
