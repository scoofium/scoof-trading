#pragma once

namespace scoof::indicator {
    // Bollinger bands: the simple moving average, and `width` standard deviations above and
    // below it.
    struct BandsValue final {
        double upper = 0.0;
        double middle = 0.0;
        double lower = 0.0;

        friend constexpr bool operator==(const BandsValue&, const BandsValue&) noexcept = default;
    };
}
