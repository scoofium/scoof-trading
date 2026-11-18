#include "engine/indicator/Ema.h"

namespace scoof::indicator {
    void Ema::update(const double input) noexcept {
        if (_count < _period) {
            // The first period: their simple average.
            ++_count;
            _value += (input - _value) / static_cast<double>(_count);
            return;
        }
        _value += _alpha * (input - _value);
    }
}
