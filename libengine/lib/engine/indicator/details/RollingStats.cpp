#include "engine/indicator/details/RollingStats.h"

#include <algorithm>

namespace scoof::indicator::details {
    void RollingStats::push(const double value) {
        const double mean = _mean;
        if (const auto old = _window.push(value)) {
            // One in, one out: the count stays.
            _mean += (value - *old) / static_cast<double>(_window.size());
            _m2 += (value - *old) * (value - _mean + *old - mean);
        } else {
            _mean += (value - mean) / static_cast<double>(_window.size());
            _m2 += (value - mean) * (value - _mean);
        }
        // Rounding can leave a constant window's sum of squares just below zero.
        _m2 = std::max(_m2, 0.0);
    }
}
