#include "engine/indicator/Bollinger.h"

#include <cmath>

namespace scoof::indicator {
    void Bollinger::update(const double input) {
        _stats.push(input);
        const double middle = _stats.mean();
        const double offset = _width * std::sqrt(_stats.variance());
        _value = BandsValue{.upper = middle + offset, .middle = middle, .lower = middle - offset};
    }
}
