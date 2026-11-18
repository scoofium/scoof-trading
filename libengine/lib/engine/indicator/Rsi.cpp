#include "engine/indicator/Rsi.h"

#include <algorithm>

namespace scoof::indicator {
    void Rsi::update(const double input) noexcept {
        if (!_last) {
            _last = input;
            return;
        }
        const double change = input - *_last;
        _last = input;
        const double gain = std::max(change, 0.0);
        const double loss = std::max(-change, 0.0);
        const double period = static_cast<double>(_period);
        if (_changes < _period) {
            ++_changes;
            _gain += gain / period;
            _loss += loss / period;
            if (_changes < _period) {
                return;
            }
        } else {
            _gain = (_gain * (period - 1.0) + gain) / period;
            _loss = (_loss * (period - 1.0) + loss) / period;
        }
        const double moved = _gain + _loss;
        _value = moved == 0.0 ? 50.0 : 100.0 * _gain / moved;
    }
}
